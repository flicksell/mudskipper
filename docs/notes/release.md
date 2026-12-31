# Releases

How `mud` is built for people who do not build it from source, how to cut a release, what each build was tested on, and what is not done yet.

Released: [0.1.0](https://github.com/flicksell/mudskipper/releases/tag/v0.1.0), on 2026-12-27.

## What a release holds

[`.github/workflows/release.yml`](https://github.com/flicksell/mudskipper/blob/main/.github/workflows/release.yml) builds four archives. Each holds the stripped `mud` binary, `LICENSE`, and `THIRD-PARTY-LICENSES`: the licences of the code that is compiled in, which [`licences.sh`](https://github.com/flicksell/mudskipper/blob/main/.github/release/licences.sh) writes from `third_party/`, on Linux with that of musl. It has a `<archive>.sha256` next to it in the format of `sha256sum -c`.

| Archive | Built on | Runs on |
|---|---|---|
| `mud-x86_64-unknown-linux-musl.tar.gz` | `alpine:3.22`, by its digest (GCC 14, musl) in `ubuntu-24.04` | any x86-64 Linux |
| `mud-aarch64-unknown-linux-musl.tar.gz` | `alpine:3.22` in `ubuntu-24.04-arm` | any arm64 Linux |
| `mud-universal-apple-darwin.tar.gz` | `macos-15-intel`, Apple Clang, `arm64;x86_64` | macOS 11 or later, Apple Silicon and Intel |
| `mud-x86_64-pc-windows-msvc.zip` | `windows-latest`, MSVC, `/MT` | 64-bit Windows 10 and 11 (x86-64) |

The names carry no version: the address does, `https://github.com/flicksell/mudskipper/releases/download/<tag>/<archive>`, and `mud --version` says it.

Sizes, from run [52123039734](https://github.com/flicksell/mudskipper/actions/runs/52123039734) (2026-12-27, version 0.1.0). A week before they were a little over half that:

| Archive | Archive | Stripped binary |
|---|---|---|
| `mud-x86_64-unknown-linux-musl.tar.gz` | 3.9 MB (3,925,754 bytes) | 8.7 MB (8,730,360) |
| `mud-aarch64-unknown-linux-musl.tar.gz` | 3.5 MB (3,452,034) | 7.3 MB (7,280,632) |
| `mud-universal-apple-darwin.tar.gz` | 5.2 MB (5,234,401) | 11.3 MB (11,332,272), both slices |
| `mud-x86_64-pc-windows-msvc.zip` | 2.3 MB (2,320,035) | 5.5 MB (5,451,264) |

## Choices

**Linux: one fully static binary linked against musl**, not a glibc binary built on an old base image.

- A static musl binary has no glibc floor at all: it runs on Ubuntu 20.04 as on 26.04, on Alpine, and on anything else with a Linux kernel. An old base image only lowers the floor (manylinux_2_28 is glibc 2.28: RHEL 8, Ubuntu 18.10) and still needs a current GCC there for C++23 (gcc-toolset), and it excludes musl distributions.
- What usually makes a static binary unsafe does not apply to `mud`. It resolves no host names itself: every download is a `curl` child process ([`src/util/fetch.cpp`](https://github.com/flicksell/mudskipper/blob/main/src/util/fetch.cpp)), so musl's resolver and glibc's NSS never come into it. It looks up no users (`HOME` comes from the environment), uses no locales, and calls no `dlopen`. It runs `git`, `tar`, `curl`, CMake and the compilers with `fork` and `exec`, which a static binary does like any other. A static glibc binary, by contrast, would load NSS modules at run time for any user or host lookup and warns at link time for each.
- musl gives a new thread 128 KiB of stack, glibc 8 MiB; the binary is linked with `-z stack-size=8388608`, which musl reads from the `PT_GNU_STACK` header, so threads get glibc's size.
- The build checks that the binary has no program interpreter and no `NEEDED` entry, and runs it on the build runner's own glibc system.
- **Limit (of `mud`, not of this binary):** the CMake and Ninja that `mud` downloads are the projects' official Linux builds, linked against glibc. On a musl distribution (Alpine) `mud` itself runs, but they do not; there it takes the distribution's own from `PATH` (`apk add cmake ninja-build`; samurai, Alpine's default `ninja`, lacks `ninja -t deps`, which `mud` uses). The smoke test on Alpine installs what [Supported systems](../platforms.md#install-what-is-missing) says and sets nothing, checks that `mud` downloaded neither, and runs every step.

**macOS: one universal binary** (`arm64` and `x86_64` in one file, twice the size), not two. One archive means `install.sh` needs no architecture choice on macOS, and the binary runs under Rosetta and natively alike. The deployment target is set to **11.0** (Big Sur, the first macOS on Apple Silicon); the code compiles for it with no availability error, so nothing newer is used from the system's libc++. The build checks both slices (`lipo`), the `minos` and that only `/usr/lib` libraries are linked.

**Windows: the C and C++ runtime linked in** (`CMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded`, `/MT`, which also links the Universal CRT statically), so no Visual C++ Redistributable is needed. The build checks with `dumpbin /dependents` that no `vcruntime`, `msvcp`, `ucrtbase` or `api-ms-win-crt` DLL is imported, and with `mt.exe` that the manifest with the UTF-8 code page and `longPathAware` is still embedded. A release build without `/DEBUG` carries no symbols and writes no PDB.

**`mud --version`** prints `mud <version> (<commit> <target>)`, such as `mud 0.0.1 (bc2ee330ffe9 x86_64-unknown-linux-musl)`. The release build passes the commit with `-DMUD_COMMIT`; a build from a git checkout reads it from git when CMake configures. The target is what the binary was compiled for: each slice of the universal binary names its own.

## Tested on

Every archive is tested from the archive alone, on a machine that has none of the build: `smoke.sh` ([Linux and macOS](https://github.com/flicksell/mudskipper/blob/main/.github/release/smoke.sh)) and `smoke.ps1` ([Windows](https://github.com/flicksell/mudskipper/blob/main/.github/release/smoke.ps1)) install it with the install script, also a second time over the first, then, with only the system's folders on `PATH` (no CMake, no Ninja: `mud` downloads its own, but on Alpine) and an empty `mud` home, do what a first user does:

- `mud --version`, whose version, commit and target have to be right;
- `mud new hello`, `mud build`, `mud run`; `mud add fmt` and a program that prints with it;
- `mud add fmt nlohmann-json` in one command; `mud add fmt@11.2.0`;
- a [small CMake project](https://github.com/flicksell/mudskipper/blob/main/.github/release/packer/CMakeLists.txt) built with nothing changed or added, then with zlib from `mud` (`mud add zlib`), then back (`mud remove zlib`);
- a second build of each, which has to do nothing; `mud doctor`;
- an upgrade: a project that the newest release made and built, whose `mud.lock` has to stay as it is and whose libraries have to be used, or built again with a line that says why (not on Alpine, where 0.1.0 needs settings).

The same run then does what [Continuous integration](../continuous-integration.md) tells a user to do, on the three systems, with the archives it has built ([`ci-example.yml`](https://github.com/flicksell/mudskipper/blob/main/.github/workflows/ci-example.yml)): twice, where the second has to find every library in the cache. Started by hand it does the same with the newest release. It does not hold up the draft.

| Archive | Tested on |
|---|---|
| Linux x86-64 | containers `ubuntu:20.04` (glibc 2.31, GCC 9), `ubuntu:26.04` (current) and `alpine:3.22` (musl; its own CMake and Ninja), all on `ubuntu-24.04`; `--version` on the build runner itself |
| Linux arm64 | the same three containers on `ubuntu-24.04-arm` |
| macOS universal | `macos-15` (arm64 slice) and `macos-15-intel` (x86_64 slice), macOS 15 |
| Windows x86-64 | `windows-2022` and `windows-2025` |

**Other Linux distributions** have a workflow of their own, [`distributions.yml`](https://github.com/flicksell/mudskipper/blob/main/.github/workflows/distributions.yml), started by hand before a release (`gh workflow run distributions.yml`, all three parts; with `-f run=<id>` it installs the archives that a run of `release.yml` built, and with `-f released=true` the newest release, in place of building the commit). In containers of Fedora, Debian stable and oldstable, Arch, openSUSE Tumbleweed, Rocky Linux 9, Alpine, Nix, and the `gcc` and `silkeh/clang` images, and on arm64 of Fedora, Debian and Alpine, [`run.py`](https://github.com/flicksell/mudskipper/blob/main/tests/distributions/run.py) installs what [Supported systems](../platforms.md#install-what-is-missing) tells a user of that system to install and nothing more, then does what a first user does: a new project, a library built with CMake, one with a configure script, one with Meson and one that opens windows, and an existing CMake project with two libraries of the distribution, one of them moved to `mud` and back. When `mud` says what to install, it runs that command as it stands. It checks that every package `mud` can name exists there, and tries a user without an entry in the system, root, a home that cannot be written, a read-only root and `ccache` first on `PATH`. It takes six jobs, eight minutes from start to end and 18 minutes of machines (run [52169698775](https://github.com/flicksell/mudskipper/actions/runs/52169698775)). The transcripts are artifacts of the run.

The same workflow then runs [`later.py`](https://github.com/flicksell/mudskipper/blob/main/tests/distributions/later.py), what a user does after that, in containers of releases older and newer than those: Ubuntu 20.04, 26.04 and the one in development, Fedora 42 and Rawhide, Amazon Linux 2 with its GCC 7, and Void and Chimera with musl. A project grows by five libraries, tests and a second program, is renamed, linked to, checked out as a worktree and given to another user; it is built from other shells and with the variables that Conda, Spack, Nix, ROS and Homebrew set; then a workspace, a shared library, AddressSanitizer, Clang, libc++, another compiler first on `PATH`, German messages, and a build for arm64 that runs under QEMU. `-f part=first`, `-f part=later` or `-f part=week` runs one of the three. It takes three jobs of four to eight minutes (run [52514869841](https://github.com/flicksell/mudskipper/actions/runs/52514869841)).

Last it runs [`week.py`](https://github.com/flicksell/mudskipper/blob/main/tests/distributions/week.py), what a week of use brings, in containers of Ubuntu 24.04, Debian stable and Fedora: 0.1.0 replaced by this version and put back, `clangd` and `gdb`, the store moved to another disk and deleted in parts, uninstalling; a proxy, a network that replaces certificates, no network, servers that answer 403 and 429 or stop half-way, git over ssh, a private archive; two users with a folder of their own and with one together, `sudo mud build`, disks that let no program run; and an image with `mud`'s folder in a cache mount. Its proxies and servers are [`stand.py`](https://github.com/flicksell/mudskipper/blob/main/tests/distributions/week/stand.py), on the machine itself. It takes two jobs of about three minutes.

Not tested: macOS 11 to 14 (no standard runners), Windows 10, Linux distributions older than Ubuntu 20.04. SELinux: the runners have none, so no container is confined by it.

**The pages.** Before a release, start [`guides.yml`](https://github.com/flicksell/mudskipper/blob/main/.github/workflows/guides.yml) by hand (`gh workflow run guides.yml --ref <branch>`, and `-f only="docs/adopting.md"` for one page). On Linux and Windows, [`play.py`](https://github.com/flicksell/mudskipper/blob/main/tests/guides/play.py) does what each page tells its reader, in order, and lists every place where something else happens or something else is printed. The report is in the run's summary, and the transcripts are its artifacts.

**A day of ordinary work.** Before a release, start [`journeys.yml`](https://github.com/flicksell/mudskipper/blob/main/.github/workflows/journeys.yml) by hand (`gh workflow run journeys.yml --ref <branch>`; `-f only="tool server"` plays some, `-f systems="ubuntu-24.04"` on one system, `-f index="https://github.com/flicksell/mudskipper-index#<branch>"` with a change of the index). It plays [`tests/journeys`](https://github.com/flicksell/mudskipper/blob/main/tests/journeys/play.py) on Linux, Windows and macOS: twelve small projects of the kinds people start, from `mud new` through libraries, tests, a release build, a slip in the code and an update to a build from nothing, each held to what the documents say. It is the ordinary path on purpose, with nothing unusual about the machine or the input. The transcripts are its artifacts: read them. `ci.yml` plays the two shortest on Linux and one on Windows.

**The first hour on Windows.** Before a release, start [`first-hour.yml`](https://github.com/flicksell/mudskipper/blob/main/.github/workflows/first-hour.yml) by hand (`gh workflow run first-hour.yml --ref <branch> -f run=<id>` for the archive that a run of `release.yml` built, or `-f release=<tag>` for that of a release; without either it builds the branch as CI does, which is not quite what is released: that program needs the Visual C++ runtime), and read its transcripts. On `windows-2022` and `windows-2025`, [`sessions.py`](https://github.com/flicksell/mudskipper/blob/main/tests/first_hour/sessions.py) types what a new user would into real console windows: the install script; PowerShell, `cmd.exe`, Git Bash and a developer prompt; a user named `José Núñez` without administrator rights; deep folders, a second drive, a junction and `core.autocrlf`; the pages of the documentation; a project that uses vcpkg and one that uses `FetchContent`; files in use, no network, Ctrl-C, two builds at once; and a machine without Visual Studio, which gets it with the command in `mud`'s own error message. A command that ends otherwise than it should, or shows a wrong letter or an escape sequence, fails the run. More of its jobs play a second hour: a project that grows and moves to another folder and drive, built from every shell; folders with odd names, a `subst` drive, files that another program holds, one project in two terminals and a per-user folder that cannot be written; a machine with only MinGW, only Clang or only Visual Studio 2019; and two projects of others, `vcpkg-tool` and `cppgraphqlgen`, with one library moved over and back. Six more play a week of use ([`week.py`](https://github.com/flicksell/mudskipper/blob/main/tests/first_hour/week.py)): an upgrade from 0.1.0 and a colleague who still has it; what editors and debuggers find; proxies, replaced certificates, a server that refuses and no network at all; a workspace, a library in its own repository, a network share and two users of one machine; a store that is cleared and moved, and uninstalling; and the workflow of the page on continuous integration, with a cache that is damaged. The sixteen jobs take 5 to 20 minutes each, after one that builds the archive.

## What a release is built from

- **Every action** a workflow uses is named by its commit, with its version in a comment; a tag such as `v4` can be moved to other code. A test (`tests/e2e/test_workflows.py`) fails for one that is not. To move to a new version: `git ls-remote https://github.com/actions/checkout 'refs/tags/v4*'`, read what changed, and write the commit (of an annotated tag, the line that ends in `^{}`) and the version.
- **The Alpine image** the Linux binaries are built in is named by its digest, the same one for both architectures. To take a newer one: `docker buildx imagetools inspect alpine:3.22` prints it.
- **The libraries** compiled in are in the repository, unchanged from releases named in `third_party/README.md` with their hashes.

Not pinned: the packages `apk add` installs in that image (GCC, musl, CMake, samurai come from Alpine 3.22's repository as it is that day, signed by Alpine), Ninja from Homebrew or Chocolatey when the runner has none, and GitHub's runner images with their Xcode and Visual Studio. So the same commit built twice gives binaries that do the same and need not be the same bytes. The images the smoke tests run in are not pinned on purpose: they stand for what users have, and nothing from them goes into an archive.

## What a release proves

Today, that the download is whole. The `.sha256` comes from the same place as the archive, so whoever could replace one could replace both; `install.sh` and `install.ps1` check it and prove no more. What people trust is GitHub's HTTPS and everyone who can write to this repository.

**Attestations** are the next step, and need no key: GitHub signs, with a short-lived certificate of the run (Sigstore), a statement that this archive, by its SHA-256, came from this workflow of this repository at this commit, and records it in a public log. To add them:

1. In `release.yml`, a job of its own after the smoke tests, for a tag only, which downloads the four archives and runs `actions/attest-build-provenance` (by its commit) with `subject-path: dist/mud-*`. It needs `permissions: { contents: read, id-token: write, attestations: write }`; no other job gets those.
2. Tell users how to check an archive, with GitHub's `gh` 2.49 or later:

   ```sh
   gh attestation verify mud-x86_64-unknown-linux-musl.tar.gz --repo flicksell/mudskipper \
     --signer-workflow flicksell/mudskipper/.github/workflows/release.yml
   ```

3. The install scripts could run that where `gh` is installed. They cannot rely on it: most machines have no `gh`, and a script that only warns proves nothing.

It proves where an archive was built, not that the commit is good, and it would not stop someone who can push a tag here. Against that: a protected tag rule for `v*`, and an environment with a required reviewer on the release job, both settings of the repository.

**Signing with a key of our own** (minisign, or GPG) adds a check that does not depend on GitHub, if the key is kept off it: a person signs the four `.sha256` files on their own machine before publishing the draft, and the public key is in the README and in the install scripts. It needs someone to keep the key and a plan for losing it. The systems' own signatures (Apple, Windows) are below, under "Not done"; they decide what the system says when the program starts.

## Install scripts

- [`install.sh`](https://github.com/flicksell/mudskipper/blob/main/install.sh) (Linux, macOS): `curl -fsSL https://raw.githubusercontent.com/flicksell/mudskipper/main/install.sh | sh`
- [`install.ps1`](https://github.com/flicksell/mudskipper/blob/main/install.ps1) (Windows): `irm https://raw.githubusercontent.com/flicksell/mudskipper/main/install.ps1 | iex`

Both choose the archive for the system, download it and its `.sha256` from the newest release (below), refuse it when the checksum differs, follow a redirect to HTTPS only (`install.sh`), install into `~/.local/bin` (`%USERPROFILE%\.local\bin` on Windows), and print the line that puts that folder on `PATH` when it is not there; they change no profile and need no root or administrator. Run again, they put the new program in the place of the old one, once it has shown its version, and say which it replaced. At the end they print the command that uninstalls `mud` and its folder of libraries and tools. `MUD_INSTALL_DIR` names another folder; `MUD_DOWNLOAD_URL` another place for the archives (one release: `https://github.com/flicksell/mudskipper/releases/download/v0.1.0`; the tests: a `file://` folder or a local web server). Settings are environment variables because `irm | iex` cannot pass arguments.

Everything is in one function called on the last line, so a download that stops early runs nothing. The smoke tests check that, at seven cut points, and check that a wrong checksum installs nothing. `install.ps1` is tested in Windows PowerShell 5.1 and PowerShell 7.

The scripts at these addresses are those of `main`; `/v0.1.0/` in place of `/main/` gives those of a release, as the CI guide does.

## The newest release

While `mud` is a preview, its releases are marked as pre-releases, and what GitHub calls the latest release leaves those out: with nothing but pre-releases, `releases/latest` is a page without a release, and `releases/latest/download/<archive>` and the API's `/releases/latest` answer 404. So nothing here asks for it. [`.github/release/newest.txt`](https://github.com/flicksell/mudskipper/blob/main/.github/release/newest.txt) on `main` holds the tag of the newest published release, pre-release or not, and all read that: the two install scripts, the Homebrew tap, the Scoop bucket, and `tools/muds.sh` of the index.

**Nobody writes it by hand.** [`newest.yml`](https://github.com/flicksell/mudskipper/blob/main/.github/workflows/newest.yml) does, with a commit to `main`, when a release is published, unpublished or deleted, and once a day, which makes up for a run that failed. It takes the highest version that is published, never a draft. So between a new version in `CMakeLists.txt` and the publishing of its release, the scripts install the one before; if the file is not written, they go on doing so. A test (`tests/e2e/test_release.py`) fails when the file names a release that is not published.

The other ways are worse. GitHub's list of releases has the pre-releases, but its API answers 60 times an hour for an address without a login, which a company or a university shares, and JSON is hard to read in plain `sh`. A tag is there hours before its release.

## Package managers

Each installs the program from the released archives and builds nothing.

| Channel | What users type | Where it is |
|---|---|---|
| Homebrew (macOS, Linux) | `brew install flicksell/mud/mud` | [`flicksell/homebrew-mud`](https://github.com/flicksell/homebrew-mud), `Formula/mud.rb` |
| Scoop (Windows) | `scoop bucket add mud https://github.com/flicksell/scoop-mud`, then `scoop install mud` | [`flicksell/scoop-mud`](https://github.com/flicksell/scoop-mud), `bucket/mud.json` |
| winget (Windows) | `winget install Flicksell.Mudskipper`, once it is accepted | not proposed yet: below |

**They follow a release by themselves.** `release.yml` does nothing for them, since its token cannot write to another repository. Instead `update.yml` in each of the two looks every six hours at which release is the [newest](#the-newest-release). When that is newer than what the formula or manifest has, it writes the version, the addresses and the SHA-256 values from the `.sha256` files, checks them against those GitHub computed for the archives, and commits with that repository's own token. Then `install.yml` installs `mud` with the commands above, on macOS and on Linux (x86-64, arm64), or on Windows, and runs `mud --version`, `mud new hello` and `mud run`. It also does so every Monday. A failed run changes nothing for users, or says that the channel is broken: GitHub mails it. A draft is not taken; a pre-release is.

GitHub stops the schedules of a public repository that had no commit for 60 days. Each `update.yml` therefore enables both workflows again when it runs, which is said to start that count anew; it is not proven here. So start the two by hand after publishing (step 4 below), which also saves the wait.

**The name.** Homebrew's own formulae and casks have no `mud`, and neither do Scoop's `main` and `extras`. With Homebrew the full name is needed the first time: it adds the tap and trusts this one formula, where `brew install mud` after `brew tap flicksell/mud` is refused until `brew trust --formula flicksell/mud/mud`. After the install, `brew upgrade mud` works. Should Homebrew get a `mud` of its own, the full name still means this one.

**winget** needs a pull request to `microsoft/winget-pkgs`, which is for the owner to make. The three manifests are in [`.github/release/winget/manifests`](https://github.com/flicksell/mudskipper/tree/main/.github/release/winget/manifests), and [`winget.yml`](https://github.com/flicksell/mudskipper/blob/main/.github/workflows/winget.yml) runs `winget validate` on them, installs from them and builds a first project whenever they change on `main` (on a branch: `gh workflow run winget.yml --ref <branch>`).

The manifests name one version, and winget installs that one. So long as they are not proposed, move them to each new release once it is published, since they hold the archive's SHA-256:

```sh
cd .github/release/winget/manifests/f/Flicksell/Mudskipper
old=0.1.0 new=0.1.1 # the versions
git mv $old $new
hash=$(curl -fsSL https://github.com/flicksell/mudskipper/releases/download/v$new/mud-x86_64-pc-windows-msvc.zip.sha256 | cut -d' ' -f1 | tr a-f A-F)
perl -pi -e "s/\Q$old\E/$new/g; s/^(ReleaseDate: ).*/\${1}$(date -u +%F)/; s/^(  InstallerSha256: ).*/\${1}$hash/" $new/*.yaml
git diff HEAD
```

1. `sh .github/release/winget/submit.sh`, with `gh` signed in as the person who proposes it. It forks that repository into their account and opens the pull request.
2. Microsoft's bot asks that person to accept its contributor licence agreement, in a comment. Then its checks run, and a moderator looks at it. The program is not signed, which its malware scan may hold against it.
3. Once it is accepted, delete `.github/release/winget`, `winget.yml` and the exception for the manifests in `tests/e2e/test_workflows.py`, and add the command to the README and to Getting started. Each later version is one command on Windows: `wingetcreate update Flicksell.Mudskipper --version x.y.z --urls https://github.com/flicksell/mudskipper/releases/download/vx.y.z/mud-x86_64-pc-windows-msvc.zip --submit`.

## Cutting a release

The version is in one place: `project(mudskipper VERSION x.y.z)` in `CMakeLists.txt`.

1. On `main`: the new version there; an entry in `CHANGELOG.md` (what is under "Unreleased" gets the version as its heading); the text of the release in `docs/notes/release-x.y.z.md`, with full addresses for its links; the version in the workflow of `docs/continuous-integration.md`. `tests/e2e/test_release.py` fails until they agree. Wait for CI to pass. (Dry run: `gh workflow run release.yml --ref main`. It does all but the release and keeps the archives as artifacts of the run.)
2. Tag that commit and push the tag: `git tag -a vx.y.z -m "mud x.y.z" && git push origin vx.y.z`. The workflow stops at once when the tag is not the version, then builds and tests every archive and makes a **draft** release with the archives, their checksums and that text, marked as a pre-release. It never publishes.
3. On GitHub, open the draft under Releases, read it, leave "Set as a pre-release" on, and press Publish. That starts `newest.yml`, which writes the version into `.github/release/newest.txt` on `main` within a minute or two (so `git pull` before the next push), and five minutes later at most, the time GitHub keeps the old file, the install scripts install it. To check: `curl -fsSL https://raw.githubusercontent.com/flicksell/mudskipper/main/.github/release/newest.txt` prints `vx.y.z`. If it does not, `gh workflow run newest.yml`.
4. Homebrew and Scoop follow within six hours of that. To have it at once, and to see that they work: `gh workflow run update.yml --repo flicksell/homebrew-mud` and `gh workflow run update.yml --repo flicksell/scoop-mud`. If one says that the workflow is disabled, `gh workflow enable update.yml --repo <the same>` first.
5. The winget manifests, so long as they are not proposed: the commands under "Package managers".

A machine that GitHub does not find within 15 minutes cancels its job (`macos-15` was scarce in December 2026), and then no draft is made. `gh run rerun <run> --failed` runs that job and the rest again, with the same archives.

A failed run leaves no release: fix, delete the tag (`git push origin :refs/tags/vx.y.z`, then `git tag -d vx.y.z`), and tag again. A draft that is not wanted is deleted on its page.

## Not done

- **macOS signing and notarisation.** The binary is ad-hoc signed by the linker (which Apple Silicon requires) but not with a Developer ID, and not notarised. A file downloaded with a browser gets the `com.apple.quarantine` attribute, and Gatekeeper then refuses to run it ("cannot be opened because Apple cannot check it for malicious software"). A file downloaded with `curl` gets no such attribute and runs, which is why `install.sh` works and has nothing to tell a macOS user. Release notes should say: install with `install.sh`; if you downloaded the archive with a browser, run `xattr -d com.apple.quarantine ./mud` once (or allow it in System Settings, Privacy & Security). To do it properly: an Apple Developer Program membership, a Developer ID Application certificate and an app-specific password or API key as Actions secrets, `codesign --options runtime --timestamp`, then `xcrun notarytool submit --wait` on a zip of the binary (a bare binary cannot be stapled; Gatekeeper checks the ticket online).
- **Windows code signing.** `mud.exe` is not Authenticode-signed. A browser download is marked as coming from the internet; started from Explorer, SmartScreen shows "Windows protected your PC" until the file has a reputation, and Smart App Control (Windows 11) may block an unsigned program outright. `install.ps1` downloads with `Invoke-WebRequest`, which adds no such mark. To do: a code-signing certificate (an OV or EV certificate on a hardware token, or Azure Trusted Signing, which works from Actions) and `signtool sign /fd sha256 /tr <timestamp server> /td sha256` before packaging.
- **Homebrew's own formulae.** homebrew-core needs a build from source with its CMake, and enough users to pass its notability rule. Until then there is the tap.
- **winget.** Prepared, not proposed: "Package managers" above.
- **apt (and rpm).** `.deb` and `.rpm` packages of the static binary (with `nfpm` or `cargo-deb`-like tooling) attached to the release are easy; an apt repository additionally needs a GPG signing key kept as a secret and hosting for the `Release` and `Packages` files.
- **Other targets.** No Windows arm64 build (`install.ps1` refuses ARM64 Windows), no Linux riscv64 or 32-bit builds.
- **Provenance.** No archive says who built it, from what: "What a release proves" above. No SBOM either; what is compiled in is listed in [`third_party/README.md`](https://github.com/flicksell/mudskipper/blob/main/third_party/README.md).

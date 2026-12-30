# Prebuilt libraries: what is sound, and in what order

As of 30 December 2026, `mud` 0.1.1. Ten libraries (nlohmann-json, zlib, libpng, fmt, spdlog, imgui, openssl, glfw, abseil, glslang) were built by the same `mud` on eight Linux systems, two Windows and an Intel Mac with three Xcodes, their keys, inputs and files compared, and a program that uses nine of them (all but glfw) linked and run with every compiler against the entries of the others of its system. Runs: [builds](https://github.com/flicksell/mudskipper/actions/runs/52742347131), [links](https://github.com/flicksell/mudskipper/actions/runs/52749974099), [macOS links](https://github.com/flicksell/mudskipper/actions/runs/52752398158), [the crash](https://github.com/flicksell/mudskipper/actions/runs/52752731038).

## Proposal

| | What a user sets | Sound today? | Saves |
|---|---|---|---|
| **(a) Your machines and your CI share a store.** First | One setting that names a folder or a bucket | After the three changes below | The engine example: 4.0 min to 8 s on Linux, 4.2 min to 20 s on Windows, for a download of 45 MB. Qt: 16.6 min to 1.3 s (74 MB) and 18.5 min to 4.6 s (173 MB). Plus the time of the download |
| **(b) Export and import by hand.** With (a): it is the same archive, without the transport | A command each way | As (a) | The same, once |
| **(c) Public libraries from the index's builds.** Not now | Nothing | No | The same, for those whose compiler matches to the package revision: few on Linux |

**(a) and (b)** fetch by the full key and accept nothing else, so an entry is used only where `mud` would have built it from the same inputs. An archive holds the entry, its key object and the SHA-256 of every file, checked when it is unpacked. A place is trusted as far as whoever can write to it: a pull request from outside may read and never write. On a miss `mud` builds, as today.

What has to change first, each a change of the key and so one rebuild for every user, best made together:

1. **The assembler and the linker go into the key** (GNU and LLVM, by version). They are not there, and that is the one silent wrong binary found: see "The crash" below. On one machine they change together with the compiler; between machines they need not.
2. **What the key does not know about the machine**: which musl; the processor, for libraries that build for the one they find (`gmp` and `openblas` do, as the index has them). Such an entry is marked and never leaves its machine, until its recipe builds for every processor.
3. **The home folder.** Two users' entries have one key and different files: `.pc` files, and compiled code in abseil and openssl, name the folder they were installed in. OpenSSL reads its configuration from there, so a path in another user's home is a security fault and not a blemish. The first version shares only between homes with the same path, which is every CI job that sets `MUD_HOME`, and says so otherwise. Rewriting text files and refusing entries whose code holds the path can come later.

**(c)** needs all of this, a fixed home for the builds, signatures, and a rule for "close enough", because equal keys are too rare: an Ubuntu 24.04 with last month's updates matches nothing from one with this month's. The rule that held in every link tried is **the same or an older toolchain, C library and SDK than the user's, never a newer one**, as Microsoft states for its own. On Linux nobody promises it. When nothing matches, `mud` would say which input differs and build.

## What is in a key, and what differs

| Two machines | Keys that agree | What differs |
|---|---|---|
| Two runners of one image, Ubuntu 24.04 | 10 of 10 | |
| Two runners of one image, Windows 2025 | 10 of 10 | |
| One machine, two home folders | 10 of 10 | (recipes that use `mud`'s own Ninja or CMake: none, until the key of 17) |
| Ubuntu 24.04 runner and an updated `ubuntu:24.04` | 0 of 10 | The compiler's file (`13.3.0-6ubuntu2~24.04.1` and `~24.04.2`); openssl: also Perl's |
| Ubuntu 24.04, updated and as released | 0 | GCC 13.3 and 13.2, libstdc++'s date; glfw: five X11 libraries |
| Windows 2022 and 2025 | 0 | MSVC 19.44 and 19.52; openssl: also the paths and hashes of `nmake` and `perl` |
| Xcode 16.4, 26.2, 26.3 on one Mac | 0 | Compiler, libc++'s macros; 16.4: also the SDK |
| Ubuntu 22.04, 26.04, Debian 13, Fedora 45, Alpine 3.22 | 0 | GCC, C library, all of glfw's X11 |
| `cpp` 17, 20, 23 | 0 | `cpp` alone |

- **The compiler's file is a real reason in general and none in this pair**: the two package revisions made the same code in every object of the ten. That cannot be known beforehand, so it stays.
- **It is needed.** GCC on the Ubuntu 26.04 runner builds for `x86-64-v3` and the one in the `ubuntu:26.04` container does not; both say 15.2.0. A key of versions would give an older processor a library it cannot run.
- **`cpp` is an accident for six of the ten**: zlib, libpng, glfw, glslang, nlohmann-json and openssl are the same under all three. Which libraries ignore it is known only once one is configured, so taking it out needs a step like `trimmed`. It is worth doing before (c), which it makes up to three times smaller.
- **Left as they are**: the hash of `perl` and of the X11 libraries, which follow every update of the system and did not change the result here; the path of Python (glslang), which also says which modules it has.
- **Taken out with `mud_abi` 17**: the folder of a recipe's tools. `mud`'s own Ninja lies under `<home>`, so pixman or glib had another key for each user, against what [store.md](../contracts/store.md) says of `<home>`. With their tools in two folders, openssl, pixman, libffi and libepoxy now have [one key and the same files](https://github.com/flicksell/mudskipper/actions/runs/52754397212).

## Same key, same files?

- **Linux**: every file is the same byte for byte, but for one object of openssl that holds the time of its build.
- **Windows**: every object holds its time in its header, and archives hold it again. Without those, the code of every object is the same, but for that one of openssl.
- **As root** `mud` builds in a private copy of the source, so the file names in assertions differ from a user's. Nothing else does.
- None of it matters to a program that links them.

## Other keys, linked all the same

| Library from | Linked by | |
|---|---|---|
| GCC 11.4, 13.2, 13.3, 14.2 | the same or a newer GCC, to 16.2 | works |
| GCC 13.3, 14.2 | GCC 12.4 and 13.2 on Ubuntu 24.04, Clang 18 | works |
| Any glibc from 2.39 on, or Alpine | Ubuntu 22.04 (glibc 2.35, GCC 11.4) | does not link: `__isoc23_strtol`, `__cxa_call_terminate`, `_M_replace_cold` |
| Any glibc | Alpine | does not link: `__memcpy_chk` |
| Ubuntu 26.04, Fedora 45 | any older Linux with glibc from 2.39 on | **links without a word, and crashes** |
| MSVC 19.44 | 19.52 | works |
| MSVC 19.52 | 19.44 | does not link: `__std_rotate` |
| Apple Clang 1700.0.13, 1700.6.3, 1700.6.4 | each other | works, in all nine pairs |

**The crash.** OpenSSL's `RAND_bytes` calls the wrong function. Newer binutils (2.46, 2.47) mark `push symbol@GOTPCREL(%rip)` as an instruction the linker may rewrite (`R_X86_64_GOTPCRELX`); 2.42 marks it as one it may not. The crash fits an older linker that takes the instruction for a call and rewrites it as one. The same libraries work with the newer linkers. It is plain C, so no C++ compatibility rule would have caught it.

What the makers promise:

- Microsoft: what 2015 to 2026 built links together, [with a linker at least as new as the newest of it](https://learn.microsoft.com/en-us/cpp/porting/binary-compat-2015-2017?view=msvc-170), and never across versions with `/GL`.
- GNU: a program keeps working with a [newer libstdc++, not with an older one](https://gcc.gnu.org/onlinedocs/libstdc++/manual/abi.html). The page is about the shared library; for static libraries and older linkers no promise was found.
- Apple: no document was found.

## How others do it

| | What they do | What it says to `mud` |
|---|---|---|
| [vcpkg](https://learn.microsoft.com/en-us/vcpkg/reference/binarycaching#abi-hash) | Hashes the compilers' files, CMake's version, the recipe and the triplet; no assembler or C library | The same key as `mud`'s, with the same misses at each compiler update, and it is used in earnest for (a) |
| [Conan](https://docs.conan.io/2/reference/extensions/binary_compatibility.html) | Compiler by its major version, and by default another `cppstd` is taken as compatible | Many more hits, by a promise nobody makes. abseil's installed `options.h` differs between 17 and 20 |
| [Nix](https://nix.dev/manual/nix/latest/command-ref/conf-file.html#conf-require-sigs) | Hashes everything down to the C library; refuses an unsigned download | Sound because it brings its own toolchain. `mud` uses the machine's |
| [Spack](https://spack.readthedocs.io/en/latest/binary_caches.html) | Signed; rewrites the install path, with padding in binaries | What sharing between different homes costs |
| [Homebrew](https://docs.brew.sh/Bottles) | One bottle per macOS release, default options, a fixed prefix, the oldest processor | (c) works where there is one toolchain and one path |
| [Cargo](https://doc.rust-lang.org/cargo/reference/build-cache.html), [sccache](https://github.com/mozilla/sccache#known-caveats) | Nothing shared; sccache by object, and paths have to match | Paths are everyone's trouble |
| [Bazel](https://bazel.build/remote/caching) | Warns that compilers outside the workspace are not tracked, so two users wrongly share | What leaving the toolchain out costs |

## Size, and where it could be

The index records what each build left on the disk, to 0.1 GiB, sources and dependencies included: 20 GiB for 375 libraries on Linux, 25 for 372 on macOS, 41 for 375 on Windows. So these are rough. Entries pack to a quarter on Linux and a sixth on Windows: some 5 GB for one compiler and one profile on Linux, 7 GB on Windows. Two profiles and three values of `cpp` make six of each.

| | Limits, as documented today |
|---|---|
| [GitHub releases](https://docs.github.com/en/repositories/releasing-projects-on-github/about-releases) | 1000 files a release, each under 2 GiB; no limit on the whole or on traffic |
| [GitHub's container registry](https://docs.github.com/en/billing/concepts/product-billing/github-packages) | Free at present, with a month's notice of a change; 10 GB a layer. Homebrew's bottles are there |
| [GitHub Actions' cache](https://docs.github.com/en/actions/reference/workflows-and-actions/dependency-caching) | 10 GB a repository by default, gone after 7 days unused. For (a) within one repository, what [the guide](../continuous-integration.md) does already |

## Not covered

Apple silicon (no machine came), Release entries linked into programs, shared libraries, whether two editions of Visual Studio hold the same `cl.exe`, and Ubuntu runners with two different images: both had the same one, so the updated container stands in for it.

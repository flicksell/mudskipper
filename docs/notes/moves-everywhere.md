# Moving every library of real projects, on Windows and macOS

Someone with a CMake project builds it with `mud build` as it is, and then moves its libraries to `mud` one after another. On Linux that was measured in [moving-over.md](moving-over.md) and [measured-2026-12-26.md](measured-2026-12-26.md). This does it on Windows and macOS, with every library of each project and not with two.

**How.** [moved.py](../../tests/sweep/moved.py) `--every`, started by the Wrapped Project Sweep with `moves`: build the project, then for each library that `mud status` offers, by name, `mud add`, `mud build`, the project's tests and its program where they passed before. A library stays moved while the next one is tried. One that stops is taken back with `mud remove`, but first what its error says is done. At the end the last one is taken back and then all the others, with a build after each. What is linked is read from `build.ninja`. The projects are in [moves.toml](../../tests/sweep/moves.toml): on Windows vcpkg (a manifest or ports), a system-wide Boost, archives of a library's publisher, FetchContent and submodules; on macOS Homebrew, the SDK's libraries and frameworks, FetchContent.

**Before** is `main` at 2e7baeec, on 30 December 2026. **After** is this branch; a project whose stops were fixed ran again, not each time all twenty.

| | Linux, on 26 December | Windows, before | Windows, after | macOS, before | macOS, after |
|---|---:|---:|---:|---:|---:|
| Projects with a move | 26 | 13 | 19 | 6 | 12 |
| Moves tried | 44 | 51 | 65 | 24 | 59 |
| **Build** | 35 | **41** | **63** | **22** | **56** |
| of those, after what the error says was done | not tried | - | 3 | - | - |
| of those, nothing in the project uses the library | 1 | 1 | 1 | 0 | 6 |
| Stop | 9 | 10 | 2 | 2 | 3 |
| Build again after `mud remove` | all | all | all | all | all |

Of the moves tried both times on Windows, 41 of 49 built before and 47 after. Two more that stopped before came along with another library afterwards, and `mud status` no longer offers them.

What stops: SFML on both systems (SimpleNES), libevent on Windows (coturn), and on macOS curl (WeeChat, fixed after its run: below) and FFmpeg (timg: it needs `nasm`, and the error says `brew install nasm`). Three on Windows go on after what their error says: Boost built as a shared library (i2pd), protobuf moved with abseil (nemo-speech), Meson installed for libpq (coturn). i2pd's OpenSSL needs [a change of the index](https://github.com/flicksell/mudskipper-index/pull/31), and was measured with it.

**What nothing uses:** NumCpp's Boost on both systems, which it looks up and does not include, and five of fheroes2's on macOS (`flac`, `fluidsynth`, `libvorbis`, `libxmp`, `opusfile`): `mud status` offers them because Homebrew's SDL2_mixer asks pkg-config for them, and after the add `mud build` says that nothing uses them. Those five should not be offered. In WeeChat `mud build` says that cJSON is also still taken from the machine through pkg-config, which was not looked into. No other move leaves the machine's copy in the link.

**Not measured.** Luanti on Windows: a port of vcpkg's does not build there. Qt was not tried in PCSX2 and zeal: it takes hours to build. On macOS eight of the twenty projects have no result: Homebrew no longer has ready-made packages for Intel Macs, so a setup takes an hour or more there, and GitHub gave out few Macs with Apple silicon.

Linux after the change, two libraries each in SuperTux, fheroes2, melonDS, lwan and forgottenserver: 9 of 10 build, and the tenth is a stop from before (forgottenserver's Boost).

## What stood in the way

Each has a test without the network that failed before.

| Seen in | What happened | Now |
|---|---|---|
| dhewm3 with SDL2, PCSX2 with libwebp, endless-sky with minizip | The project links the file that `find_library`, its own Find module or pkg-config gave. The machine's library is shared and has what it needs inside; the store's is static, and `setupapi.lib`, `libsharpyuv` and macOS's Security framework were missing | A target that links the file links what the store's target needs |
| zeal with libarchive | CMake's own `FindLibArchive` names nothing that a static libarchive needs, and does not define `LIBARCHIVE_STATIC` | Its target gets the libraries the entry was built against, and what the `.pc` files say in `Cflags.private` |
| libheif, SuperTux, zeal | `unresolved external symbol __imp_deflate`: vcpkg has the headers of all libraries in one folder, and with it on the command line for another library the header of vcpkg's DLL was read. On Linux and macOS the store's came first already | On Windows too; also headers that the store has in a folder of their own (`freetype2`), those of a library that only came along with a moved one, and packages that a subfolder of the project looks up |
| dhewm3 with curl | OpenAL's `AL/al.h` was only found because curl's include folder has it too, and that one had gone | The folder beside each library that stays comes last |
| coturn with OpenSSL | vcpkg looks OpenSSL up into the variables of `FindOpenSSL` (`LIB_EAY_DEBUG`), and sets `OPENSSL_ROOT_DIR`, where that module then looks alone. Users of Homebrew set it too | Both are the store's for the time of the lookup |
| WeeChat with curl, on macOS | `${LIBCURL_LDFLAGS}` is a list in CMake, which takes the second word of `-framework SystemConfiguration` for a library | `mud`'s `.pc` files have it as one word |
| libheif with libtiff | libtiff's package links `libjpeg-turbo::jpeg` and looks nothing up; the static one is called `jpeg-static`. On every system | The plain name is defined |
| thrift with libevent | libevent's package leaves `LIBEVENT_LIBRARIES`, which thrift's own module then does not look for; asked twice, it finds an empty one | The module looks for itself |

And what cannot move says so:

- **SimpleNES asks for SFML 2.** `mud add sfml` built for nine minutes first. It now says so at once: an error where the machine's package shows that it takes its own major version only, a warning where the project's own module decides, as here.
- **coturn links `libevent::openssl`**, and the index's libevent is built without OpenSSL. The error names the target.
- **nemo-speech with abseil:** the machine's protobuf calls functions with that abseil's version in their names. The error says `mud add protobuf`, and with it both move.
- **OpenRCT2** on Windows named neither FreeType nor libpng, which it lacks. Variables that CMake says are `NOTFOUND` are now traced to their library.
- **i2pd on Windows** defines `BOOST_PROGRAM_OPTIONS_DYN_LINK`. The error says to build Boost as a shared library, and with that it builds.

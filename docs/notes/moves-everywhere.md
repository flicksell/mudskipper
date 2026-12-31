# Moving every library of real projects, on Windows and macOS

Someone with a CMake project builds it with `mud build` as it is, and then moves its libraries to `mud` one after another. On Linux that was measured in [moving-over.md](moving-over.md) and [measured-2026-12-26.md](measured-2026-12-26.md). This does it on Windows and macOS, with every library of each project and not with two.

**How.** [moved.py](../../tests/sweep/moved.py) `--every`, started by the Wrapped Project Sweep with `moves`: build the project, then for each library that `mud status` offers, by name, `mud add`, `mud build`, the project's tests and its program where they passed before. A library stays moved while the next one is tried. One that stops is taken back with `mud remove`, but first what its error says is done. At the end the last one is taken back and then all the others, with a build after each. What is linked is read from `build.ninja`. The projects are in [moves.toml](../../tests/sweep/moves.toml): on Windows vcpkg (a manifest or ports), a system-wide Boost, archives of a library's publisher, FetchContent and submodules; on macOS Homebrew, the SDK's libraries and frameworks, FetchContent.

<!-- RESULT -->

## What stood in the way

Each has a test without the network that failed before.

| Seen in | What happened | Now |
|---|---|---|
| dhewm3 with SDL2, PCSX2 with libwebp, endless-sky with minizip | The project links the file that `find_library`, its own Find module or pkg-config gave. The machine's library is shared and has what it needs inside; the store's is static, and `setupapi.lib`, `libsharpyuv` and macOS's Security framework were missing | A target that links the file links what the store's target needs |
| zeal with libarchive | CMake's own `FindLibArchive` names nothing that a static libarchive needs, and does not define `LIBARCHIVE_STATIC` | Its target gets the libraries the entry was built against, and what the `.pc` files say in `Cflags.private` |
| libheif, SuperTux, zeal | `unresolved external symbol __imp_deflate`: vcpkg has the headers of all libraries in one folder, and with it on the command line for another library the header of vcpkg's DLL was read. On Linux and macOS the store's came first already | On Windows too; also headers that the store has in a folder of their own (`freetype2`), those of a library that only came along with a moved one, and packages that a subfolder of the project looks up |
| dhewm3 with curl | OpenAL's `AL/al.h` was only found because curl's include folder has it too, and that one had gone | The folder beside each library that stays comes last |
| coturn with OpenSSL | vcpkg looks OpenSSL up into the variables of `FindOpenSSL` (`LIB_EAY_DEBUG`), and sets `OPENSSL_ROOT_DIR`, where that module then looks alone. Users of Homebrew set it too | Both are the store's for the time of the lookup |
| libheif with libtiff | libtiff's package links `libjpeg-turbo::jpeg` and looks nothing up; the static one is called `jpeg-static`. On every system | The plain name is defined |
| thrift with libevent | libevent's package leaves `LIBEVENT_LIBRARIES`, which thrift's own module then does not look for; asked twice, it finds an empty one | The module looks for itself |

And what cannot move says so:

- **SimpleNES asks for SFML 2.** `mud add sfml` built for nine minutes first. It now says so at once: an error where the machine's package shows that it takes its own major version only, a warning where the project's own module decides, as here.
- **coturn links `libevent::openssl`**, and the index's libevent is built without OpenSSL. The error names the target.
- **nemo-speech with abseil:** the machine's protobuf calls functions with that abseil's version in their names. The error says `mud add protobuf`, and with it both move.
- **OpenRCT2** on Windows named neither FreeType nor libpng, which it lacks. Variables that CMake says are `NOTFOUND` are now traced to their library.
- **i2pd on Windows** defines `BOOST_PROGRAM_OPTIONS_DYN_LINK`. The error says to build Boost as a shared library, and with that it builds.

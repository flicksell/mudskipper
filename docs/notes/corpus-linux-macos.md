# Corpus on Linux and macOS

Ranks 1 to 50 of `corpus/libraries.toml` through `tests/corpus/run.py`, in `.github/workflows/corpus.yml` run [50490442519](https://github.com/flicksell/mudskipper/actions/runs/50490442519) on branch `corpus-3`, on four machine kinds: Ubuntu 24.04 containers on x86-64 with the toolchain only (`minimal`) and with the distribution `-dev` packages of the corpus libraries (`loaded`), the same minimal image on arm64, and a standard `macos-15` arm64 runner with its Homebrew. Each machine kind runs in 6 shards; times are per library, on 3 or 4 cores.

## Results

- Linux x86-64 minimal: **42 of 50** work
- Linux x86-64 loaded: **42 of 50**
- Linux arm64 minimal: **42 of 50**
- macOS 15 arm64: **42 of 50**

`compare.py` on minimal against loaded: no library works on one and not the other, no linked library outside the platform, and the only `system_paths` differences are platform packages (OpenGL and X11 libraries for sdl3, libtiff, libwebp, glfw and qt).

| Rank | Library | CMake | Build | Linux x86-64 minimal | Linux x86-64 loaded | Linux arm64 minimal | macOS 15 arm64 |
|---:|---|---|---|---|---|---|---|
| 1 | openssl | no | commands | pass (63s) | pass (101s) | pass (62s) | pass (94s) |
| 2 | zstd | yes | cmake | pass (18s) | pass (13s) | pass (15s) | pass (13s) |
| 3 | curl | yes | cmake | pass (79s) | pass (79s) | pass (81s) | pass (117s) |
| 4 | sqlite3 | no | sources | pass (33s) | pass (26s) | pass (34s) | pass (31s) |
| 5 | protobuf | yes | cmake | pass (649s) | pass (667s) | pass (452s) | pass (470s) |
| 6 | lz4 | partial | cmake | pass (7s) | pass (8s) | pass (8s) | pass (13s) |
| 7 | fmt | yes | cmake | pass (4s) | pass (6s) | pass (6s) | pass (7s) |
| 8 | nlohmann-json | yes | cmake | pass (4s) | pass (3s) | pass (4s) | pass (4s) |
| 9 | libjpeg-turbo | yes | cmake | pass (18s) | pass (18s) | pass (19s) | pass (19s) |
| 10 | zlib | yes | cmake | pass (3s) | pass (2s) | pass (2s) | pass (6s) |
| 11 | glib | no | - | no index entry | no index entry | no index entry | no index entry |
| 12 | xz | yes | cmake | pass (7s) | pass (8s) | pass (6s) | pass (21s) |
| 13 | ffmpeg | no | - | no index entry | no index entry | no index entry | no index entry |
| 14 | opencv | yes | cmake | pass (1056s) | pass (734s) | pass (712s) | pass (713s) |
| 15 | expat | partial | cmake | pass (5s) | pass (5s) | pass (6s) | pass (8s) |
| 16 | libpng | yes | cmake | pass (4s) | pass (3s) | pass (4s) | pass (7s) |
| 17 | freetype | yes | cmake | pass (12s) | pass (11s) | pass (9s) | pass (9s) |
| 18 | spdlog | yes | cmake | pass (13s) | pass (15s) | pass (16s) | pass (17s) |
| 19 | libuv | yes | cmake | pass (3s) | pass (5s) | pass (4s) | pass (7s) |
| 20 | abseil | yes | cmake | pass (65s) | pass (50s) | pass (53s) | pass (238s) |
| 21 | boost | partial | cmake | pass (205s) | pass (208s) | pass (212s) | pass (238s) |
| 22 | brotli | yes | cmake | pass (15s) | pass (12s) | pass (13s) | pass (13s) |
| 23 | bzip2 | no | sources | pass (4s) | pass (4s) | pass (3s) | pass (4s) |
| 24 | sdl3 | yes | cmake | pass (35s) | pass (43s) | pass (39s) | pass (58s) |
| 25 | libpq | no | - | no index entry | no index entry | no index entry | no index entry |
| 26 | libxml2 | yes | cmake | pass (12s) | pass (9s) | pass (11s) | pass (12s) |
| 27 | pcre2 | yes | cmake | pass (7s) | pass (7s) | pass (10s) | pass (9s) |
| 28 | icu | no | - | no index entry | no index entry | no index entry | no index entry |
| 29 | libtiff | yes | cmake | pass (7s) | pass (8s) | pass (6s) | pass (10s) |
| 30 | libusb | no | - | no index entry | no index entry | no index entry | no index entry |
| 31 | libwebp | yes | cmake | pass (9s) | pass (14s) | pass (8s) | pass (14s) |
| 32 | rapidjson | yes | cmake | pass (2s) | pass (2s) | pass (4s) | pass (5s) |
| 33 | fontconfig | no | - | no index entry | no index entry | no index entry | no index entry |
| 34 | harfbuzz | yes | cmake | pass (199s) | pass (149s) | pass (138s) | pass (148s) |
| 35 | stb | no | sources | pass (2s) | pass (2s) | pass (2s) | pass (3s) |
| 36 | gmp | no | - | no index entry | no index entry | no index entry | no index entry |
| 37 | glfw | yes | cmake | pass (3s) | pass (5s) | pass (4s) | pass (9s) |
| 38 | qt | yes | cmake | pass (1787s) | pass (1355s) | pass (1219s) | pass (961s) |
| 39 | grpc | partial | cmake | pass (2167s) | pass (2183s) | pass (2290s) | pass (1805s) |
| 40 | imgui | no | sources | pass (12s) | pass (10s) | pass (10s) | pass (11s) |
| 41 | onetbb | yes | cmake | pass (25s) | pass (26s) | pass (12s) | pass (17s) |
| 42 | flatbuffers | yes | cmake | pass (15s) | pass (17s) | pass (19s) | pass (19s) |
| 43 | openjpeg | yes | cmake | pass (6s) | pass (9s) | pass (7s) | pass (10s) |
| 44 | snappy | yes | cmake | pass (5s) | pass (4s) | pass (5s) | pass (8s) |
| 45 | cairo | no | - | no index entry | no index entry | no index entry | no index entry |
| 46 | googletest | yes | cmake | pass (15s) | pass (12s) | pass (15s) | pass (16s) |
| 47 | lcms2 | yes | cmake | pass (5s) | pass (5s) | pass (5s) | pass (4s) |
| 48 | libsodium | no | commands | pass (15s) | pass (19s) | pass (17s) | pass (42s) |
| 49 | libevent | yes | cmake | pass (11s) | pass (18s) | pass (14s) | pass (29s) |
| 50 | mbedtls | partial | cmake | pass (11s) | pass (8s) | pass (13s) | pass (11s) |

## What changed since the previous run

Run [50478043041](https://github.com/flicksell/mudskipper/actions/runs/50478043041) on `corpus-2` had 40 of 50 on Linux and 41 on macOS; qt failed on all four machines and grpc on the three Linux ones. A run of those two alone ([50486099164](https://github.com/flicksell/mudskipper/actions/runs/50486099164)) passed both on all four before this full run.

- **Config packages nested in a store entry's loading.** Qt built, installed and passed the checks, then the consumer failed with `` `corpus-qt` requires `Qt6Core`, which the store's copy does not satisfy ``: Qt6Core's `FindWrapZLIB.cmake` looks up `Qt6BundledZLIB` (`PATHS ${CMAKE_CURRENT_LIST_DIR}/.. NO_DEFAULT_PATH`), a config package Qt installs beside it that cannot be loaded alone and so is in `broken_configs`, not among the entry's packages, and the hook answered "not a dependency of this build". The hook now treats a lookup made while a store entry's package is being loaded the way it already treated the library's own config files: a config file inside the entry's prefix, or a prefix of what it was built against, answers it, from a folder the lookup names or from one of those prefixes searched as CMake searches a prefix, confined, with its targets checked against those prefixes ([interception.md](../contracts/interception.md), "Nested in a store entry"). The entry's own Find modules (`FindWrapZLIB`, `FindWrapAtomic`, `FindWrapRt`) were already answered so. Once the entry is loaded, such a package is not offered to the project's own lookups. The hook was not told about the broken packages: the prefixes it already has say what an entry installed, and no new state is needed to keep them out of top-level lookups.
- **`.pc` requirements nothing provides.** grpc failed on Linux with `` `grpc` picked up openssl.pc from the machine (lib/pkgconfig/grpc++.pc) ``: gRPC writes `Requires.private: libcares openssl re2 zlib` into `grpc.pc` and `grpc++.pc` whatever its SSL provider is, and builds its own BoringSSL. The check never looked at the machine; it refused every required module that neither the entry, what it was built against, nor the system `.pc` folder provides, and called that a pickup. Such a module is now not a leak, on any platform: it is recorded in the entry's metadata as `unresolved_requires` and warned about once when the entry is built (`` `grpc`: grpc++.pc requires `openssl`, which nothing in this build provides ``). All four machines record the same two (`grpc.pc` and `grpc++.pc` require `openssl`), the minimal and the loaded machine alike; nothing else in the corpus has one. A path from the machine inside a `.pc` file and a `-l` that names no library of the build or the platform are still leaks ([interception.md](../contracts/interception.md), "Leak checks").
- The runner keeps each entry's `unresolved_requires` in `results.json`.

## Contracts made false, and corrected

- [interception.md](../contracts/interception.md), "Answering `find_package`": a lookup nested in a store entry's loading for a config package the entry installed but the probe could not load alone was "not found"; the `library` row now covers the entry's trees, and "Nested in a store entry" states the rule.
- [interception.md](../contracts/interception.md), "Leak checks", and [store.md](../contracts/store.md), "Entry metadata": an unprovided `Requires` module was a leak; it is now `unresolved_requires`. The contract had not described the `.pc` name checks at all; item 3 now does.

## Still failing

Nothing with an index entry. The eight libraries without one (glib, ffmpeg, libpq, icu, libusb, fontconfig, gmp, cairo) are not run.

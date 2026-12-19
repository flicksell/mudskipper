# Corpus on Linux and macOS

Ranks 1 to 50 of `corpus/libraries.toml` through `tests/corpus/run.py`, in `.github/workflows/corpus.yml` run [50478043041](https://github.com/flicksell/mudskipper/actions/runs/50478043041) on branch `corpus-2`, on four machine kinds: Ubuntu 24.04 containers on x86-64 with the toolchain only (`minimal`) and with the distribution `-dev` packages of the corpus libraries (`loaded`), the same minimal image on arm64, and a standard `macos-15` arm64 runner with its Homebrew. Each machine kind runs in 6 shards; times are per library, on 3 or 4 cores.

## Results

- Linux x86-64 minimal: **40 of 50** work
- Linux x86-64 loaded: **40 of 50**
- Linux arm64 minimal: **40 of 50**
- macOS 15 arm64: **41 of 50**

`compare.py` on minimal against loaded: no library works on one and not the other, no linked library outside the platform, and the only `system_paths` differences are platform packages (OpenGL and X11 libraries for sdl3, libtiff, libwebp, glfw and qt).

| Rank | Library | CMake | Build | Linux x86-64 minimal | Linux x86-64 loaded | Linux arm64 minimal | macOS 15 arm64 |
|---:|---|---|---|---|---|---|---|
| 1 | openssl | no | commands | pass (75s) | pass (98s) | pass (44s) | pass (83s) |
| 2 | zstd | yes | cmake | pass (14s) | pass (16s) | pass (15s) | pass (15s) |
| 3 | curl | yes | cmake | pass (76s) | pass (107s) | pass (79s) | pass (100s) |
| 4 | sqlite3 | no | sources | pass (27s) | pass (25s) | pass (36s) | pass (23s) |
| 5 | protobuf | yes | cmake | pass (508s) | pass (438s) | pass (493s) | pass (554s) |
| 6 | lz4 | partial | cmake | pass (7s) | pass (9s) | pass (7s) | pass (10s) |
| 7 | fmt | yes | cmake | pass (5s) | pass (6s) | pass (4s) | pass (7s) |
| 8 | nlohmann-json | yes | cmake | pass (3s) | pass (3s) | pass (4s) | pass (4s) |
| 9 | libjpeg-turbo | yes | cmake | pass (17s) | pass (23s) | pass (19s) | pass (22s) |
| 10 | zlib | yes | cmake | pass (2s) | pass (2s) | pass (2s) | pass (5s) |
| 11 | glib | no | - | no index entry | no index entry | no index entry | no index entry |
| 12 | xz | yes | cmake | pass (7s) | pass (10s) | pass (7s) | pass (13s) |
| 13 | ffmpeg | no | - | no index entry | no index entry | no index entry | no index entry |
| 14 | opencv | yes | cmake | pass (819s) | pass (924s) | pass (764s) | pass (768s) |
| 15 | expat | partial | cmake | pass (5s) | pass (6s) | pass (5s) | pass (10s) |
| 16 | libpng | yes | cmake | pass (3s) | pass (3s) | pass (4s) | pass (5s) |
| 17 | freetype | yes | cmake | pass (11s) | pass (9s) | pass (10s) | pass (10s) |
| 18 | spdlog | yes | cmake | pass (14s) | pass (18s) | pass (18s) | pass (14s) |
| 19 | libuv | yes | cmake | pass (4s) | pass (5s) | pass (3s) | pass (6s) |
| 20 | abseil | yes | cmake | pass (51s) | pass (62s) | pass (62s) | pass (188s) |
| 21 | boost | partial | cmake | pass (202s) | pass (274s) | pass (208s) | pass (250s) |
| 22 | brotli | yes | cmake | pass (12s) | pass (11s) | pass (14s) | pass (12s) |
| 23 | bzip2 | no | sources | pass (3s) | pass (3s) | pass (3s) | pass (4s) |
| 24 | sdl3 | yes | cmake | pass (36s) | pass (46s) | pass (41s) | pass (45s) |
| 25 | libpq | no | - | no index entry | no index entry | no index entry | no index entry |
| 26 | libxml2 | yes | cmake | pass (10s) | pass (11s) | pass (11s) | pass (9s) |
| 27 | pcre2 | yes | cmake | pass (7s) | pass (9s) | pass (9s) | pass (12s) |
| 28 | icu | no | - | no index entry | no index entry | no index entry | no index entry |
| 29 | libtiff | yes | cmake | pass (6s) | pass (5s) | pass (6s) | pass (10s) |
| 30 | libusb | no | - | no index entry | no index entry | no index entry | no index entry |
| 31 | libwebp | yes | cmake | pass (10s) | pass (13s) | pass (6s) | pass (13s) |
| 32 | rapidjson | yes | cmake | pass (2s) | pass (2s) | pass (2s) | pass (3s) |
| 33 | fontconfig | no | - | no index entry | no index entry | no index entry | no index entry |
| 34 | harfbuzz | yes | cmake | pass (144s) | pass (141s) | pass (150s) | pass (157s) |
| 35 | stb | no | sources | pass (2s) | pass (2s) | pass (2s) | pass (3s) |
| 36 | gmp | no | - | no index entry | no index entry | no index entry | no index entry |
| 37 | glfw | yes | cmake | pass (4s) | pass (5s) | pass (3s) | pass (9s) |
| 38 | qt | yes | cmake | fail (1203s) | fail (1525s) | fail (1313s) | fail (944s) |
| 39 | grpc | partial | cmake | fail (2173s) | fail (2842s) | fail (2237s) | pass (2289s) |
| 40 | imgui | no | sources | pass (9s) | pass (9s) | pass (10s) | pass (8s) |
| 41 | onetbb | yes | cmake | pass (20s) | pass (17s) | pass (15s) | pass (16s) |
| 42 | flatbuffers | yes | cmake | pass (16s) | pass (18s) | pass (20s) | pass (14s) |
| 43 | openjpeg | yes | cmake | pass (7s) | pass (8s) | pass (5s) | pass (11s) |
| 44 | snappy | yes | cmake | pass (4s) | pass (5s) | pass (6s) | pass (8s) |
| 45 | cairo | no | - | no index entry | no index entry | no index entry | no index entry |
| 46 | googletest | yes | cmake | pass (11s) | pass (11s) | pass (16s) | pass (14s) |
| 47 | lcms2 | yes | cmake | pass (4s) | pass (4s) | pass (5s) | pass (6s) |
| 48 | libsodium | no | commands | pass (15s) | pass (21s) | pass (17s) | pass (33s) |
| 49 | libevent | yes | cmake | pass (15s) | pass (17s) | pass (10s) | pass (31s) |
| 50 | mbedtls | partial | cmake | pass (8s) | pass (10s) | pass (14s) | pass (13s) |

## What changed since the previous run

- **No-CMake libraries with an index entry run.** The runner used to skip every library marked `cmake = "no"`. It now runs each one the index has an entry for, whatever its build: openssl and libsodium (`commands`), sqlite3, bzip2, stb and imgui (`sources`) work on all four machines. The other eight (glib, ffmpeg, libpq, icu, libusb, fontconfig, gmp, cairo) are reported as having no index entry.
- **Per-library timeout.** `timeout` in `consumers.toml` raises the runner's per-command timeout: Qt 3600 seconds, gRPC 5400 (gRPC builds abseil, protobuf, re2, c-ares and its BoringSSL first: 36 to 55 minutes on the Linux runners, 38 to 42 on macOS, over the old 30-minute limit). The job timeout is 240 minutes.
- **Installed copies of source files.** Qt failed the installed-files check on `/usr/local/` in `lib/cmake/Qt6/QtBuildPathsHelpers.cmake`, a default install prefix in one of the build helpers Qt installs unchanged from its sources. The same files name `/tmp`, `/opt`, `/opt/homebrew`, pkg-config folders and `/usr/libexec/PlistBuddy`. A file installed as an unchanged copy of a source file of the same name is no longer read: it holds what the authors wrote, the same on every machine ([interception.md](../contracts/interception.md), "Leak checks").
- **Probe.** Qt6Core was recorded as broken ("links Qt6::ZlibPrivate, which Qt6ZlibPrivate defines and Qt6Core does not load") because Qt6Concurrent, probed before it, had loaded Qt6Core and its dependencies first, and Qt's config files skip a package already found. What a package's own config files asked for in any lookup of the probe now counts as loaded by it.
- **Qt without frameworks.** On macOS Qt builds its modules as frameworks, static ones too, which the shared-library check refuses: the index entry sets `FEATURE_framework = false`.
- **macOS in the workflow**, and the runner keeps the whole output of a failed stage and the project's `requests.json` under `logs/`.

## Still failing

- **qt** (all four): Qt builds, installs and passes the checks, then the consumer's configure fails: `` error: `corpus-qt` requires `Qt6Core`, which the store's copy does not satisfy ``. The consumer's hook log shows the cause: Qt6Core's `FindWrapZLIB.cmake` asks for `Qt6BundledZLIB`, a config package qt installs, and the hook answers "not a dependency of this build". The root project's hook knows only the packages in the entry's metadata (`packages`, plus `find` names), while the probe knows every config package the prefix holds. `Qt6BundledZLIB` is most likely recorded in `broken_configs` because it cannot be loaded alone (its config file calls Qt functions that only `Qt6` defines), so it is left out. Fix to make: give the root project's hook every config package an entry installed, broken ones included, as the probe does.
- **grpc** (Linux; it works on macOS): `` error: `grpc` picked up openssl.pc from the machine (lib/pkgconfig/grpc++.pc) ``. gRPC writes `Requires.private: libcares openssl re2 zlib` into `grpc.pc` and `grpc++.pc` whatever its SSL provider is (a literal in its `CMakeLists.txt`), so with its own BoringSSL the file names a module that no package provides. The `.pc` name check runs on Linux only. No option changes the line, and gRPC 1.86 does not build against OpenSSL 4, so the index cannot make `openssl.pc` exist. The message is also wrong on the minimal machine, which has no `openssl.pc`: nothing was picked up; the module is missing everywhere.

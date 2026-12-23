# If CMake builds it, does `mud build`? 40 projects nobody had looked at

[like-cmake.md](like-cmake.md) makes a claim: if plain CMake builds a project on a machine, `mud build` builds it there. It was measured on the 40 projects it was developed against. This is the same measure on 40 new ones ([held-out-2.toml](../../tests/sweep/held-out-2.toml)), drawn by the rule of [held-out-projects.md](held-out-projects.md) and listed with their setups (commit 47d6d01) before anything was run. `mud` is `main` at 56681a6; nothing in `src/` or `registry/` was changed.

## Result

| | Linux | Windows | macOS |
|---|---:|---:|---:|
| Projects with instructions for the system, or none against it | 40 | 31 | 37 |
| Run | 40 | 31 | 27 |
| Plain CMake builds | 27 | 21 | 19 |
| `mud build` builds, with nothing added | 27 | 21 | 19 |
| Both | 27 | 21 | 19 |
| **CMake yes, `mud` no** | **0** | **0** | **0** |
| CMake no, `mud` yes | 1 | 0 | 0 |

The claim held in all 67 cases, on 32 different projects. The one the other way is libtorrent on Linux: its instructions for Ubuntu do not name OpenSSL, plain CMake stops there, and `mud build` builds it after the `mud add openssl` its error names.

**`mud add` is not as good.** Six trials: all six projects build after the add, one of them only once `nasm` is installed as the error says; in five the added library is what is then linked, and in one the add silently does nothing. See "Moving one library over".

**What 0 of 67 can bear.** With no failure in 67 pairs, a true failure rate of up to about one in twenty would still give this result one time in thirty, and the pairs are not independent (the same project on three systems). On Linux alone it is 0 of 27.

**Is it the same build?** A `mud build` that exits with 0 could have built less. The number of steps Ninja ran is the same in both builds for 60 of the 67, and one to three higher under `mud` in six, where Ninja ran CMake again or wrote a file for the C++ module scan. The last is Vita3K on Windows, 184 fewer: `mud` built the curl it declares with `FetchContent` in the store, not in the project. CGAL has no steps in either: at its root there is only a header library. The options a configure found and switched on were not compared, because `mud` shows a configure's output only when it fails.

| Run | What |
|---|---|
| [51180271465](https://github.com/flicksell/mudskipper/actions/runs/51180271465) | Linux, all; Windows, 29 on `windows-2022` |
| [51180278344](https://github.com/flicksell/mudskipper/actions/runs/51180278344) | Windows, Eglantine and Geant4 on `windows-latest`: their pages name Visual Studio 2026, the others' mostly 2022 |
| [51180284942](https://github.com/flicksell/mudskipper/actions/runs/51180284942) | macOS. Six jobs (10 projects) got no runner and were not run again |
| [51203422992](https://github.com/flicksell/mudskipper/actions/runs/51203422992), [51203428811](https://github.com/flicksell/mudskipper/actions/runs/51203428811) | The three corrected setups below |
| [51203434914](https://github.com/flicksell/mudskipper/actions/runs/51203434914) | The `mud add` trials ([held-out-2-adds.toml](../../tests/sweep/held-out-2-adds.toml)) |
| [51223958655](https://github.com/flicksell/mudskipper/actions/runs/51223958655), [51225061404](https://github.com/flicksell/mudskipper/actions/runs/51225061404) | What the trials link, and the reproduction ([held-out-check.yml](../../.github/workflows/held-out-check.yml)) |

**Setups corrected after the first run**, all three transcription errors; no other result was run again:

- CGAL, Windows: the setup listed libraries and a tool vcpkg no longer has; its page says `vcpkg install cgal`. Then both build.
- forgottenserver, Windows: its `vcpkg install` was run in the clone, where the project's own `vcpkg.json` makes it refuse; its page runs it in vcpkg's folder. Then both build.
- Eglantine, Windows: the Vulkan SDK's `Bin` was not on `PATH`, where its installer puts it. Plain CMake then goes on and fails at its last link.

## The projects

The number is how many packages the build took from the machine, by `mud`'s own count at its end; 0 is "nothing from this machine but its platform". "-" is a system the project's instructions rule out, "no runner" a macOS job that never started, "neither" a project that plain CMake does not build there, and `mud` neither.

| Project | Version | Linux | Windows | macOS |
|---|---|---|---|---|
| *Command-line tools* | | | | |
| android-file-transfer | v4.6 | both, 4 | - | no runner |
| timewarrior | v1.10.0 | both, 0 | - | no runner |
| args | 6.6.1 | both, 0 | both, 0 | both, 0 |
| rang | v3.3 | both, 0 | both, 0 | both, 0 |
| argh | c3f0d8c | both, 0 | both, 0 | no runner |
| *Games* | | | | |
| magnum | b45274c | both, 1 | both, 1 | both, 2 |
| NoahGameFrame | 857a0f8 | neither | neither | - |
| Warzone 2100 | 4.7.0 | both, 28 | setup failed | no runner |
| fheroes2 | 1.1.18 | both, 3 | both, 3 | both, 9 |
| xray-16 | 2a8e514 | both, 9 | - | both, 8 |
| *Emulators* | | | | |
| Cemu | v2.6 | neither | neither | neither |
| unicorn | 2.1.4 | both, 0 | both, 0 | no runner |
| Eglantine | v1.1.0 | neither | neither | neither |
| Vita3K | 7546104 | neither | both, 2 | both, 10 |
| melonDS | 1.1 | both, 10 | neither | both, 6 |
| *GUI applications* | | | | |
| vicinae | v0.31.2 | neither | both, 3 | neither |
| olive | 7e0e94a | setup failed | neither | neither |
| albert | v35.2.0 | neither | - | neither |
| mixxx | 2.6.1 | both, 69 | both, 69 | both, 81 |
| LibreCAD | v2.2.1.6 | both, 3 | neither | both, 3 |
| *Servers* | | | | |
| forgottenserver | v1.6 | both, 8 | both, 7 | both, 8 |
| Sapphire | 620aed1 | both, 2 | both, 1 | both, 1 |
| DarkflameServer | v3.4.0 | neither | neither | neither |
| vix | v3.0.2 | both, 0 | both, 0 | both, 0 |
| ngrest | 75801cd | neither | neither | neither |
| *Scientific* | | | | |
| TileDB | 2.30.1 | neither | both, 11 | both, 15 |
| deal.II | v9.8.0 | both, 1 | neither | no runner |
| ITK | v5.4.8 | both, 4 | both, 5 | both, 8 |
| Trilinos | 17.3.0 | neither | - | no runner |
| Geant4 | v11.5.0 | both, 2 | both, 0 | both, 2 |
| *Libraries* | | | | |
| librealsense | v2.59.2 | neither | both, 0 (and 1 download) | no runner |
| CGAL | v6.2.1 | both, 0 | both, 0 | both, 1 |
| libtorrent | v2.1.3 | `mud` only, after `mud add openssl` | both, 2 | no runner |
| lwan | v0.7 | both, 4 | - | setup failed |
| projectM | v4.1.8 | both, 0 | both, 2 | both, 1 |
| *Embedded-style C* | | | | |
| awtk | 2.0.0 | both, 12 | both, 0 | both, 0 |
| unqlite | 1.2.1 | both, 0 | both, 0 | no runner |
| flutter-pi | 1.1.1 | both, 15 | - | - |
| paho.mqtt.embedded-c | 6035ea2 | both, 0 | - | - |
| acados | v0.6.2 | both, 0 | - | both, 0 |

A second `mud build` with nothing changed took 3.5 s at most (ITK on Windows), else 1.1 s or less.

vicinae on Windows is the one that needed the fallback to plain `FetchContent` ("mud's copies do not fit").

## Moving one library over: `mud add`

Three projects of different kinds, on Linux: in each kind, the project that takes the most from the machine and has a library in the index to replace. In each, the first and the last by name of the index libraries it looks up. The build after the add was checked for what it links, not only for its exit code.

| Project (kind) | From the machine | Added | Builds | The program is then linked with |
|---|---:|---|---|---|
| mixxx (GUI) | 69 | `ffmpeg` | not at first: `ffmpeg` needs `nasm`, and the error says how to install it. With `nasm`, yes | the store's |
| | | `zlib` | yes | the store's |
| Warzone 2100 (game) | 28 | `curl` | yes | the store's, with the store's OpenSSL |
| | | `zlib` | yes | the store's |
| melonDS (emulator) | 10 | `zstd` | yes | the store's |
| | | `enet` | yes | **the machine's: the add did nothing** |

With zlib, and with zstd in melonDS, the program still loads the machine's shared copy too, through the machine's own libraries (Qt and others). That comes of moving one library at a time, and stops when what needs it has moved as well.

### New: an added library whose store copy has no `.pc` file is not used by a pkg-config lookup, silently

Fixed since: [moving-over.md](moving-over.md).

melonDS looks enet up with `pkg_check_modules(ENet REQUIRED IMPORTED_TARGET libenet)`. After `mud add enet` the build succeeds, `mud status` lists `enet` as "mud store 1.3.18, isolated", and the program is still linked with `/usr/lib/x86_64-linux-gnu/libenet.so`. The store's enet installs no `libenet.pc`, so pkg-config goes on to the machine's.

```cmake
cmake_minimum_required(VERSION 3.20)
project(pc C)
find_package(PkgConfig REQUIRED)
pkg_check_modules(DEP REQUIRED IMPORTED_TARGET libenet)
add_executable(pc main.c)
target_link_libraries(pc PRIVATE PkgConfig::DEP)
```

`mud add enet && mud build`, reproduced on Linux (run 51225061404):

- With `libenet-dev` installed: it builds, with the machine's enet and no word of it.
- Without it: "The following required packages were not found", and `mud status` says `libenet  not found ... mud add enet`, which was done.

This is worse than a failure: the user believes the library has moved. It applies to any entry whose build installs no `.pc` file, when the project asks pkg-config.

### New: `mud status` calls a library that came from the store by pkg-config the machine's

Fixed since: [moving-over.md](moving-over.md).

With `mud add zstd` and `libzstd` for `libenet` above, the store's `libzstd.a` is linked, as it should be. `mud status` lists it twice, as `zstd  mud store 1.6.0, isolated` and as `libzstd  pkg-config: /s/h/store/zstd-..., not isolated  not in the index: mud add <name> --git <url>`, and the build ends with "Using 1 package from this machine". So the count at the end does not go down after an add that worked, and is the same as after one that did nothing. The counts in the table of projects are from before any add, so this does not touch them.

### Already known

- `ffmpeg` needs `nasm`, and stops with how to install it ([held-out-projects.md](held-out-projects.md), "Failures by cause").

## Where plain CMake does not build

Nothing is measured there. `mud build` with nothing added builds none of them either, where the setup got as far as trying.

| Project | System | Why |
|---|---|---|
| albert | Linux, macOS | Needs Qt; neither its README nor its website says what to install |
| Cemu | all | Linux: vcpkg does not start, probably for want of `zip`, which its list for Ubuntu does not name. Windows: a tool package vcpkg downloads is gone (404). macOS: its OpenSSL does not build |
| DarkflameServer | all | Linux, macOS: a library made by `ExternalProject_Add` that Ninja has no rule for. Windows: does not link (`BCryptGenRandom`) |
| deal.II | Windows | Finds the runner's MinGW Fortran, which does not work with MSVC |
| Eglantine | all | Linux: its list is for Ubuntu 26.04. Windows: its Debug build does not link with the Release Qt it downloads. macOS: Homebrew's Catch2 does not compile |
| LibreCAD | Windows | Freetype, which its Windows instructions do not name |
| librealsense | Linux | A libusb made by `ExternalProject_Add` that Ninja has no rule for |
| lwan | macOS | Setup: Homebrew has no `lua@5.1` any more |
| melonDS | Windows | Its instructions are for MSYS2's GCC: no setup written |
| ngrest | all | Linux: runs its code generator before it is built. Windows: `sys/time.h`. macOS: refused by CMake 4 |
| NoahGameFrame | Linux, Windows | Linux: its own dependency script needs `wget`, which it does not name. Windows: C++17 is not switched on |
| olive | all | Linux: the OpenColorIO it says to build does not compile with GCC 13 (setup). Windows, macOS: uses FFmpeg functions since removed |
| TileDB | Linux | vcpkg does not start, probably for want of `zip`, which its instructions do not name |
| Trilinos | Linux | All its packages, as its instructions say, need NetCDF, which they do not name |
| vicinae | Linux, macOS | Linux: Qt Multimedia, which its list does not name. macOS: a standard library newer than the runner's |
| Vita3K | Linux | An `install()` form that CMake stops on |
| Warzone 2100 | Windows | Setup: a Python package vcpkg installs does not work with the runner's Python |
| libtorrent | Linux | OpenSSL, above |

## The draw

The same eight searches as before, on 2026-12-22, down the same order (stars), past every project taken or left out last time; the reason each was left out still holds. The rules are those of [held-out-projects.md](held-out-projects.md), with rule 4 read as "builds for one of the three hosts measured: Linux on x86-64, Windows on x64, macOS on arm64". No project was left out by rule 5 (deal.II's page says up to an hour, not more). No candidate was tried first. Versions by the same rule: the newest release, or the head of the default branch where that is more than three years old or its name moves (argh, magnum, NoahGameFrame, xray-16, Vita3K, olive, Sapphire, ngrest, paho).

Left out, in the order met:

| Kind | In the lists or the index | No `CMakeLists.txt` at the root | Rule 4 |
|---|---|---|---|
| `cli` | CLIUtils/CLI11, tukaani-project/xz | anomalyco/blood | |
| `game` | OpenRCT2/OpenRCT2, fogleman/Craft, diasurgical/DevilutionX, recastnavigation/recastnavigation, endless-sky/endless-sky | The-Powder-Toy/The-Powder-Toy, RandyGaul/cute_headers, NetHack/NetHack | |
| `emulator` | mgba-emu/mgba | xenia-project/xenia | FEX-Emu/FEX (ARM64 Linux only), ptitSeb/box64 (Linux not on x86-64) |
| `qt` | | filecxx/FileCentipede, visualfc/liteide, pawelsalawa/letos | nodegui/nodegui (an npm package) |
| `server` | OpenRCT2/OpenRCT2, userver-framework/userver | yinqiwen/ardb, lavabit/magma, ylmbtm/GameProject3, vergecurrency/verge, ayushsharma82/ESP-DASH, boazsegev/iodine, FantasticLBP/knowledge-kit, ohler55/agoo, rxrbln/t2sde, ngircd/ngircd, xiph/Icecast-Server, eModbus/eModbus, cculianu/Fulcrum, jamesroberts/fastwsgi, eelcocramer/node-bluetooth-serial-port | |
| `scientific-computing` | | ArashPartow/exprtk, openhpc/ohpc | |
| `library` | ocornut/imgui, curl/curl, wolfpld/tracy, libcpr/cpr | libimobiledevice/libimobiledevice, RandyGaul/cute_headers, Arduino-IRremote/Arduino-IRremote, attractivechaos/klib | |
| `embedded`, C | raysan5/raylib | alibaba/AliOS-Things, armink/FlashDB, ARMmbed/DAPLink, cleanflight/cleanflight, armink/EasyFlash, CANopenNode/CANopenNode, cesanta/mjs, sbabic/swupdate, cesanta/elk, symisc/sod, buserror/simavr, sbrin/lopaka, pikasTech/PikaPython, ghaerr/elks, Xilinx/Vitis-Tutorials, pellepl/spiffs, embox/embox, QuantumLeaps/modern-embedded-programming-course | apache/nuttx, eclipse-threadx/threadx (operating systems for boards), InfiniTimeOrg/InfiniTime (firmware) |

**Setups** are from each project's README or the page it names. Where Ubuntu 24.04 does not have a package of a list, it is left out and the list's comment says so. olive's page is offline and was read in the Internet Archive. Magnum's option for SDL applications was not set: its page gives it as an example.

## Against the first run

| | Linux | Windows | macOS |
|---|---:|---:|---:|
| First run: `mud build` builds, of all | 10 / 40 (25%) | 6 / 38 (16%) | 10 / 39 (26%) |
| This run: `mud build` builds, of those run, nothing added | 27 / 40 (68%) | 21 / 31 (68%) | 19 / 27 (70%) |
| This run: plain CMake builds, of those run | 27 / 40 (68%) | 21 / 31 (68%) | 19 / 27 (70%) |

The two rows of `mud` are not the same measure: the first run installed nothing on the machine, this one installs what each project says. What compares is the gap to plain CMake. In the first run a problem in `mud` stopped 11 projects on Linux, 13 on Windows and 10 on macOS, and a library the index lacked, installed or not, about as many again. In this one no project builds with CMake and not with `mud`, and these are projects the change was not made against. The claim of [like-cmake.md](like-cmake.md) held where it was not fitted.

The other half of the promise, moving libraries over one at a time, is not there yet. Nothing broke, and five of six libraries really moved, but the sixth only looked moved, and the count `mud build` ends with cannot tell the two apart. Six trials are few; what they found is a kind of lookup (pkg-config, for a library whose store copy has no `.pc` file), which many projects use.

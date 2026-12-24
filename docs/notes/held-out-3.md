# The same question again: 40 more projects nobody had looked at

[held-out-2.md](held-out-2.md) asked whether `mud build` builds what plain CMake builds, on 40 unseen projects: it did, 67 times of 67. Much has changed under it since (the hardening of every build, and `mud add` reaching every kind of lookup, [moving-over.md](moving-over.md)), so this asks again, on 40 others ([held-out-3.toml](../../tests/sweep/held-out-3.toml)). And it asks what was never asked of unseen projects in any number: does `mud add` then really move a library?

The list, the setups and both measures were committed (54100a8) before anything was run. `mud` is `main` at cd70cf7; nothing in `src/` or `registry/` was changed.

## Result

**Not final:** six jobs with a corrected setup and all of macOS are still to come.

| | Linux | Windows |
|---|---:|---:|
| Projects | 40 | 36 |
| Plain CMake builds | 30 | 20 |
| `mud build` builds, with nothing added | 31 | 20 |
| Both | 30 | 20 |
| **CMake yes, `mud` no** | **0** | **0** |
| CMake no, `mud` yes | 1 | 0 |

## Moving one library over: `mud add`

(Still being measured.)

## The projects

The number is how many packages the build took from the machine, by `mud`'s own count at its end; 0 is "nothing from this machine but its platform". "-" is a system the project's instructions rule out, "no runner" a macOS job that had not run when this was written, "neither" a project that plain CMake does not build there, and `mud` neither.

| Project | Version | Linux | Windows | macOS |
|---|---|---|---|---|
| *Command-line tools* | | | | |
| cli | v2.3.0 | both, 0 | both, 0 | no runner |
| clipp | v1.5.0 | both, 0 | both, 0 | no runner |
| evihcra | v0.1.4 | both, 0 | both, 0 | no runner |
| xtd | v0.1.3-beta | neither | neither | no runner |
| slop | v7.7 | both, 5 | - | - |
| *Games* | | | | |
| julius | v1.8.0 | both, 3 | both, 0 | no runner |
| ozz-animation | 0.17.0 | `mud` only | both, 0 | no runner |
| supertux | v0.7.0.1 | both, 14 | both, 13 | no runner |
| widelands | v1.3.1 | both, 10 | neither | no runner |
| fallout1-ce | v1.1.0 | neither | both, 0 | no runner |
| *Emulators* | | | | |
| simplenes | v2 | both, 1 | neither | no runner |
| 86box | v6.0 | neither | neither | no runner |
| triton | c1e57f0 | both, 3 | neither | no runner |
| furnace | v0.6.8.3 | both, 13 | both, 0 | no runner |
| sogen | 24f4b40 | both, 10 | neither | no runner |
| *GUI applications* | | | | |
| librum | v.0.12.2 | neither | both, 1 | - |
| hotspot | v1.6.0 | both, 10 | - | - |
| qgroundcontrol | v5.1.5 | both, 23 | both, 2 | no runner |
| apkstudio | v7.0.1 | both, 1 | both, 1 | no runner |
| fluentui | 1.7.7 | both, 4 | both, 1 | no runner |
| *Servers* | | | | |
| fineftp-server | v1.6.0 | both, 1 | both, 1 | no runner |
| nemo-speech | v0.3.1 | both, 1 | neither | no runner |
| porla | v0.55.2 | both, 8 | neither | no runner |
| lru-cache | 13f30ad | neither | neither | no runner |
| pss | cb6dac5 | setup failed | both, 0 | - |
| *Scientific* | | | | |
| amgcl | 1.5.1 | both, 3 | both, 1 | no runner |
| amrex | 26.12 | both, 1 | both, 1 | no runner |
| datoviz | v0.4.0rc3 | both, 3 | both, 7 | no runner |
| avogadrolibs | 2.1.0 | neither | neither | no runner |
| vexcl | db0bc97 | both, 4 | neither | no runner |
| *Libraries* | | | | |
| bdwgc | v8.2.12 | both, 0 | neither | no runner |
| rttr | 7edbd58 | neither | neither | no runner |
| indicators | 3872f37 | both, 0 | neither | no runner |
| etl | 20.49.0 | both, 0 | both, 0 | no runner |
| contour | v0.8.0.9335 | neither | neither | no runner |
| *Embedded-style C* | | | | |
| libvncserver | LibVNCServer-0.9.15 | both, 2 | both, 1 | no runner |
| cmsis-dsp | v1.18.0 | both, 0 | both, 0 | no runner |
| odas | 004cb82 | both, 4 | - | - |
| berry | 9f6fbc9 | both, 0 | neither | no runner |
| nanomodbus | v1.24.1 | both, 0 | - | - |

(Still being measured.)

## Where plain CMake does not build

(Still being measured.)

## Setups corrected

By the rule of the second run: where plain CMake stopped on something the project's page names and my setup got wrong or left out, the setup was corrected and that job alone was run again. No other result was run again.

| Project | System | What was wrong |
|---|---|---|
| hotspot | Linux | KDDockWidgets, which its page says to build from source, went by that library's own default into a folder CMake does not search. Now into `/usr/local` |
| 86Box | Linux | Its page builds with Qt 6 and lists Qt 6's packages; v6.0 asks for Qt 5 unless told `USE_QT6=ON` |
| PSS | Linux | ACE, which its page says to build, was built, and its `make install` failed. PSS takes it from the folder it is built in |
| AMReX | Windows | The two MPI packages I named are not on Chocolatey. MPI now comes from Microsoft's installers |
| datoviz | Windows | vcpkg, which its page names, was left out, and CMake found another Python than the one with the packages its page names |
| NeMo-Speech.cpp | Windows | SentencePiece, which its page names, was left out; then corrected a second time, as CMake took the release library for a Debug build |
| bdwgc | Windows | libatomic_ops, which its page says to clone where the compiler has no atomic intrinsics, was left out |
| SimpleNES | Windows | Its page asks for SFML 2; vcpkg now gives SFML 3. Now the 2.6.2 it links to |
| Widelands | Windows | Its page asks for GLEW or glbinding and uses GLEW unless told; its own vcpkg list has only glbinding |

Not corrected, because the page does not say it: a list that lacks a package (librum, contour and avogadrolibs on Linux, fallout1-ce), or no way to install one on Windows (avogadrolibs, porla, vexcl).

## The draw

The same eight searches, on 2026-12-23, down the same order (stars), past every project taken or left out in the first two runs; the reasons given there still hold. The rules are those of [held-out-projects.md](held-out-projects.md), rule 4 read as in the second run. No project was left out by rule 5. No candidate was tried first. Versions by the same rule: the newest release, or the head of the default branch where that is more than three years old or there is none (Triton, sogen, lru-cache, PSS, vexcl, rttr, indicators, odas, berry).

Left out, in the order met, without those the first two runs name:

| Kind | In the lists or the index | No `CMakeLists.txt` at the root | Rule 4 |
|---|---|---|---|
| `cli` | CLIUtils/CLI11, tukaani-project/xz, Exiv2/exiv2 | tenox7/ttyplot, emersion/slurp, OleksandrChekhovskyi/hax, zpl-c/zpl, mempodippy/vlany, eafer/rdrview, ecubus/EcuBus-Pro | |
| `game` | | tomlooman/EpicSurvivalGame | |
| `emulator` | mgba-emu/mgba | xemu-project/xemu | imxieyi/Kernarium (iOS only) |
| `qt` | | pbek/QOwnNotes | |
| `server` | | HerikLyma/CPPWebFramework, matrix-construct/construct, namjaejeon/ksmbd, kashimAstro/SimpleNetwork, jwcpp/jwEngine, CZ-NIC/knot, hongliuliao/ehttp, liu-jianhao/chatRoom, 0xdead4ead/BeastHttp | |
| `scientific-computing` | | | |
| `library` | p-ranav/argparse | unikraft/unikraft, fragglet/c-algorithms | |
| `embedded`, C | raysan5/raylib | Softmotions/ejdb, ImpulseAdventure/GUIslice, rauc/rauc, rusefi/rusefi, majianjia/nnom, theEmbeddedGeorge/theEmbeddedNewTestament.github.io, korginc/logue-sdk, feaser/openblt | QuantumLeaps/qpc (for microcontrollers; its README names no build for a computer), GhostESP-Revival/GhostESP (ESP32 firmware) |

**Setups** are from each project's README or the page it names. Where a page did not settle a version, I chose: KDDockWidgets 2.1.0 (hotspot), ACE 8.0.2 (PSS), capstone 5.0.6 (Triton; Ubuntu's is older than the 5.0 it asks for), Qt 6.5.3 (FluentUI), SDL2 2.32.8 and SDL2_mixer 2.8.1 (julius on Windows). avogadrolibs is a part of a larger build, which its page prefers; it was built alone, which the page allows. 86Box's list names libsdl3-dev, which Ubuntu 24.04 does not have. 86Box (MSYS2's GCC only) and porla have no setup for Windows.

## Against the earlier runs

(Still being measured.)

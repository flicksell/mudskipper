# Moving one library over: eighteen trials of `mud add`

An open build ([wrapped.md](../contracts/wrapped.md)) starts with every library of the machine, and `mud add <name>` moves one to the store. [held-out-2.md](held-out-2.md) tried six such moves: one did nothing and was reported as done, and `mud status` called a library of the store the machine's. This is what was changed, and the same measure on ten projects.

The projects and most of the libraries were known when the changes were made, and several of the changes come from these very trials. **It is a development set, not a held-out one.**

## The rules

- **A dependency is looked up in the store first, however the project looks** ([wrapped.md](../contracts/wrapped.md), "Every lookup of a dependency reaches the store").
- **The path decides whose a package is**, not the command that found it, and one package is one row and counts once ("Where a package comes from").
- **After each build `mud` checks that each dependency was really taken**, and warns when it was not.

## The trials

The rule for choosing them was written into [held-out-2-adds.toml](../../tests/sweep/held-out-2-adds.toml) before they were run:

- The projects of [held-out-2.toml](../../tests/sweep/held-out-2.toml) that build on Linux, by the count of packages from the machine in [held-out-2.md](held-out-2.md), most first, ties in the order of the list; the first ten for which `mud status` offers a `mud add` at all.
- In each the first and the last by name of the libraries it offers one for, each on its own.

[moved.py](../../tests/sweep/moved.py) builds the project, adds the library, builds again, and reads what is linked from the link lines of `build.ninja` and from the programs, not from what `mud` says. The runs are of `held-out-check.yml`, on Ubuntu 24.04; `mud` brings CMake 4.5.

| Project | From the machine | Added | Builds | Links the store's copy | Then from the machine |
|---|---:|---|---|---|---:|
| mixxx | 45 | `benchmark` | yes | yes | 44 |
| mixxx | 45 | `zlib` | yes | yes | 44 |
| warzone2100 | 21 | `bzip2` | yes | yes | 20 |
| warzone2100 | 21 | `zlib` | yes | yes | 20 |
| melonds | 10 | `enet` | yes | yes | 9 |
| melonds | 10 | `zstd` | yes | yes | 9 |
| xray-16 | 9 | `libjpeg-turbo` | yes | yes | 8 |
| xray-16 | 9 | `sdl2` | yes | yes | 8 |
| forgottenserver | 7 | `boost` | no: it asks for Boost's `system`, which Boost dropped in 1.89 | - | - |
| forgottenserver | 7 | `zlib` | no: vcpkg's `find_package` in the way (fixed since, below) | - | - |
| android-file-transfer | 4 | `readline` | yes | yes | 4 |
| lwan | 4 | `sqlite3` | yes | yes | 3 |
| lwan | 4 | `zlib` | yes | yes | 3 |
| fheroes2 | 3 | `sdl2` | no: has to move with `sdl2_mixer` | - | - |
| fheroes2 | 3 | `zlib` | yes | yes | 2 |
| librecad | 3 | `boost` | yes | yes, its headers | 2 |
| librecad | 3 | `freetype` | yes | yes | 2 |
| sapphire | 2 | `fontconfig` | no: `fontconfig` needs `gperf`; the error says how to install it | - | - |
| geant4 (an eleventh) | 1 | `expat` | yes | yes | 0 |

Run 51240801240. 18 trials in ten projects: 14 build, and all 14 take the store's copy. The other four stop, and say why; none builds with the machine's copy and calls it done. `mud` offers nothing for flutter-pi, awtk (run 51232085193) and ITK, which are higher in the list. LibreCAD uses only headers of Boost. android-file-transfer still counts four because the store's static readline needs a curses, which its CMake then finds on the machine.

The two runs before showed what to fix: 51232085193, and 51236540242 with the first fixes. vcpkg's zlib was understood only after the last run and is not measured there again: it was reproduced with vcpkg's own toolchain file and the wrapper of the version forgottenserver pins, builds there now with the store's zlib, and has a test.

## What the trials found

Each was fixed for every project, and has a test without the network.

| Seen in | What happened | Now |
|---|---|---|
| melonDS, `enet` | The store's enet has no `.pc` file, so pkg-config gave the machine's | `mud` makes one from the library's CMake targets |
| lwan, `sqlite3` | `${SQLITE_LIBRARIES}` of `pkg_check_modules` is the bare name `sqlite3`, which the linker found on the machine. `mud` said so | The dependencies' `lib` folders come first for the linker |
| android-file-transfer, `readline` | The project's module gives `include/readline`. `readline.h` there includes `<readline/rltypedefs.h>`, which was then the machine's, of an older version: the project's check failed, and it built without readline | The dependencies' `include` folders come before the machine's for the compiler |
| forgottenserver, `zlib` | vcpkg's toolchain file puts a macro in the place of `find_package`, which first looks in vcpkg's folders. `mud`'s search went through it again, where only the store's folders count, and it stopped the configure. The file it found before is also in the module's variables | `mud` searches with CMake's own command, and drops such variables |
| ITK, `zlib` and `expat` | ITK points the lookups of the GDCM in its tree at the copies in its tree. `mud status` offered to move them, and the add then stopped the build | They count as the project's, and an add leaves them alone and says that nothing uses it |
| fheroes2, `sdl2` | The machine's SDL2_mixer wants the shared SDL2, and CMake refuses the store's static one beside it | It still stops; the help says to move `sdl2_mixer` too |

## What is left

- **Libraries that belong together** have to move together (SDL2 and SDL2_mixer). `mud` says which, and does not add the other by itself.
- **A version or component the index does not have**: forgottenserver asks for Boost's `system`, which Boost dropped in 1.89; the index has 1.93. The error names what was asked for; the library can stay on the machine. Whether that is all that stands in its way is not known: vcpkg also makes the lookup use CMake's old FindBoost module.
- **What names the machine's file itself** stays the machine's: a path written out, `NO_DEFAULT_PATH`, flags set anew after `project()`. It builds, and `mud` warns.
- **The machine's own libraries** still load the machine's copy of a library that has moved (Qt loads its zlib). Both are then in the program until what needs it moves too.
- **A CMake older than 4.1**, named by `MUD_CMAKE`, does not log what `find_library` and its kin find, so `mud status` lists those lookups only with a newer one. The check after an add does not depend on it: it reads the link.

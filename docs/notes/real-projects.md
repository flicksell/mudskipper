# Real projects again, and forty more, 2026-12-29

Does `mud` build what plain CMake builds, on real projects? About fifteen branches landed since [measured-2026-12-26.md](measured-2026-12-26.md) (building for another system, shared libraries, recovery from an interrupted build, speed after an edit, and more). This runs all 195 projects again on Linux and Windows, adds forty that nothing in this repository named, and times daily work on five of those.

## Result

**Plain CMake builds it and `mud build` does not: none.** The 195 projects make 361 pairs of a project and a system, and the forty new ones 65.

| | Linux, before | Linux, now | Windows, before | Windows, now | New, Linux | New, Windows |
|---|---:|---:|---:|---:|---:|---:|
| Tried | 190 | 190 | 171 | 171 | 40 | 25 |
| **Both build** | 132 | **132** | 100 | **100** | **36** | **18** |
| **CMake builds, `mud` does not** | 0 | **0** | 0 | **0** | **0** | **0** |
| `mud` builds, CMake does not: with nothing added | 2 | 2 | 4 | 4 | 0 | 0 |
| ... after the `mud add` its errors name | 14 | 17 | 5 | 5 | 0 | 0 |
| Neither | 41 | 38 | 59 | 60 | 4 | 7 |
| The setup failed | 1 | 1 | 3 | 2 | 0 | 0 |

Every project that built with both before does so now. No second `mud build` fails. In the 286 pairs that build with both, a first full build takes `mud` 25.8 hours and CMake 28.4; the median project takes the same (1.007 times). CMake goes first, and what a setup's package manager fetches is then there for `mud`, so the sums flatter `mud`.

macOS was not run: its machines were taken.

**Which `mud`.** 10 results are of `main` at abe56be3. The others are of 87adcd18, and those from run 52540624760 on have one or both fixes of this note as well. `main` has moved since (3df3acbe).

## What "neither" and "`mud` alone" say

- **`mud` alone, nothing added.** zopfli, Squirrel and glslViewer ask for a CMake older than 3.5, which CMake 4 refuses and `mud` allows for (Windows); ozz-animation asks for a newer CMake than Ubuntu has, and `mud` brings its own (Linux). Box2D (Linux) and protobuf (Windows) stop in a library they declare, which `mud` builds with the index's settings.
- **`mud` after adds.** The machine lacks a library, CMake stops, and `mud` names the `mud add` that gets it. Three more than in the last note on Linux, textadept and userver among them.
- **Neither.** The machine lacks something that the project's page does not name, or the project does not build there: the same places as before.
- **The setup failed.** Olive on Linux; shadPS4 and warzone2100 on Windows. FreeRDP's goes through now, and it builds with neither.

The four results of each project are in the runs' `sweep-results`.

## The forty new projects

[held-out-4.toml](../../tests/sweep/held-out-4.toml), chosen by kind before anything was run. None was named in a file or a commit of this repository. By GitHub's own count of each language, 27 have over 200,000 lines of C and C++ (OCCT and LAMMPS over two million).

| Kind | Linux | Windows |
|---|---|---|
| Games | both: uzdoom, luanti, sdlpop, godot-cpp; neither: openmw | both: uzdoom, luanti, godot-cpp |
| Emulators | both: ppsspp, flycast, snes9x; neither: azahar | both: azahar; neither: flycast |
| Databases | both: rocksdb, monetdb, kvrocks | both: monetdb; neither: rocksdb |
| Compilers, runtimes | both: hermes, wasmedge, souffle, gravity | both: wasmedge; neither: hermes, gravity |
| Scientific | both: lammps, openmm, sundials; neither: gromacs | both: lammps, openmm, sundials |
| Qt applications | both: qbittorrent, keepassxc, sqlitebrowser, stellarium, openscad | both: sqlitebrowser, stellarium |
| Servers | both: trafficserver; neither: softether | neither: softether |
| Embedded, on the host | both: lvgl, pico-sdk, zenoh-pico, iceoryx | both: lvgl, zenoh-pico, iceoryx; neither: pico-sdk |
| Command line | both: nzbget, openfpgaloader | neither: nzbget |
| Libraries | both: openvdb, libheif, pcl, occt, quantlib, libdatachannel, faiss | both: openvdb, libheif, quantlib, libdatachannel |

Why neither builds: OpenMW, Azahar and GROMACS on Linux had a setup of mine that lacked something; they run again with it corrected, and were not finished when this was written. On Windows Visual C++ stops at RocksDB's own warning as an error, Hermes and NZBGet do not link, pico-sdk's host headers do not compile, Gravity's install rules name its source folder, and Flycast wants the DirectX SDK of 2010. SoftEther does not compile on either.

Setups corrected after a first run in which neither built: OpenVDB, OpenSCAD, godot-cpp, NZBGet. RocksDB, PCL and OCCT are Release builds.

**GROMACS's quick start does not work with `mud`.** It has CMake build FFTW (`GMX_BUILD_OWN_FFTW=ON`), and GROMACS refuses that with Ninja, which is all `mud` drives. Someone who follows the page with Make has a build, and with `mud` has none. The comparison uses Ninja for both, so it cannot count this.

## Daily work, in seconds

[speed.py](../../tests/sweep/speed.py), with the same CMake and Ninja for both; medians of three, but full builds longer than six minutes were made once. `mud`, and in brackets how much more than CMake.

| Linux | quantlib | stellarium | openmm | libheif | libdatachannel |
|---|---:|---:|---:|---:|---:|
| First configure | 0.67 (+0.14) | 7.78 (**+3.27**) | 0.70 (+0.10) | 0.83 (+0.07) | 2.01 (+0.11) |
| Full build | 825 (+3.3) | 434 (+4.3) | 135 (+1.3) | 94.5 (+0.3) | 44.3 (+0.1) |
| Nothing to do | 0.06 (+0.01) | 0.05 (+0.01) | 0.03 (+0.01) | 0.10 (+0.01) | 0.02 (+0.02) |
| One source touched | 21.5 (-0.5) | 2.29 (-0.04) | 8.24 (+0.12) | 5.92 (+0.04) | 1.46 (+0.01) |
| Top `CMakeLists.txt` | 0.47 (-0.26) | 2.62 (+0.26) | 0.59 (+0.13) | 0.39 (+0.08) | 0.21 (+0.09) |
| `mud status` | 0.03 | 0.04 | 0.02 | 0.02 | 0.03 |

| Windows | quantlib | stellarium | openmm | libheif | libdatachannel |
|---|---:|---:|---:|---:|---:|
| First configure | 1.86 (+0.44) | 47.4 (**+11.9**) | 4.25 (+0.85) | 13.8 (+0.70) | 14.1 (+0.05) |
| Full build | 793 (-13) | 696 (**+57**) | 282 (+0.0) | 204 (+2.0) | 93.5 (+0.5) |
| Nothing to do | 0.14 (+0.05) | 2.35 (+0.05) | 0.12 (+0.05) | 0.37 (+0.04) | 0.10 (+0.08) |
| One source touched | 38.2 (+5.9, noise: 17 to 68 with both) | 3.62 (+0.05) | 2.15 (+0.04) | 2.91 (+0.06) | 0.65 (+0.12) |
| Top `CMakeLists.txt` | 1.18 (+0.39) | 10.8 (**+1.04**) | 2.36 (+0.57) | 8.74 (+0.52) | 0.80 (+0.37) |
| `mud status` | 0.12 | 0.13 | 0.15 | 0.15 | 0.18 |

Run 52527489189, `main` at 87adcd18. **Where `mud` costs more than a second:** Stellarium, which fetches six libraries, in its first configure on both systems and after an edit of its top file on Windows. Nothing else, but for full builds, where three seconds in 800 are not more than chance.

Stellarium again, more than CMake, with the two fixes below (runs 52557444098 and 52579082407; one full build each):

| | Linux: `main` | archive fix | both | Windows: `main` | archive fix | both |
|---|---:|---:|---:|---:|---:|---:|
| First configure | +3.27 | +4.03 | +2.09 | +11.9 | +31.4 | +38.6 |
| Full build | +4.3 | +4.6 | +29 | +57 | **+223** | **+258** |
| Top `CMakeLists.txt` | +0.26 | +2.50 | +0.29 | +1.04 | +1.45 | +1.77 |

So on Windows the archive fix makes Stellarium's **first** build slower than it was: "Left", 1.

## Fixed

1. **A zip archive with a symbolic link was refused**, though `mud` unpacks the same link from a tar archive. GitHub's zip archive of any repository with a link has one (QXlsx, which Stellarium fetches). In an open build `mud` gave up on all the project's fetched libraries and configured again; in an isolated one, or as a dependency, it is an error with no way round. The links are now made under the rules of a tar archive's: last, and never leading outside. `src/util/fetch.cpp`, `src/util/untar.cpp`; `fetch_test.cpp`, `test_archives.py`.
2. **Every edit of a CMake file configured twice** in a project that takes libraries through CPM.cmake. The lockfile's record of a fetched library is used only when a file of the project writes its source, and CPM declares from a function, so none does: the configure stopped at each library and ran again. What the project's last configure in this `.mud/` declared now counts too. `src/driver/driver.cpp`; `test_fetchcontent_declared.py` counts the configures: two before, one after.

3. **`mud test` hung on Windows at a test that does not find a DLL** (libheif, zenoh-pico), where the older CTest of the machine fails it at once. The CTest that `mud` brings lets Windows open an error window, and waits. It is asked not to now. 49228d66 on `main` cures the like for a failed `assert`, in the programs of a `mud.toml` only. `src/driver/driver.cpp`; `test_windows_console.py`.

## Left

1. **A fetched library is built without the options the project sets for it.** Stellarium passes NLopt `NLOPT_CXX ON`, the store's copy is built without it and has no `nlopt.hpp` where it looks, the build stops after about ten minutes on Windows, and `mud` starts it over with `FetchContent`. It happens once in a project. On `main` the refused archive hid it. The missing option as the reason is read from the project's CMake files and the error, not proved. The cure is to take those options into the store's build, or to notice before the build that a header is missing.
2. **Tracy's first build on Windows** takes 353 s against 191. While it configures it asks pkg-config for libcurl, finds none, and fetches it. `mud` builds what it fetched, configures again, and now pkg-config does find libcurl, `mud`'s, so the project goes down its other path and the link fails (`__imp_curl_global_init`); `mud` then starts over. That a fetched library is offered to pkg-config was reproduced with fmt; that this is why Tracy does not link is likely, not proved. In plain CMake pkg-config never finds a fetched library. It reaches the project's `CMAKE_PREFIX_PATH` as well, so the change is not small.
3. **ArrayFire on Linux links 516 programs again at every build**, 83 s with nothing changed, against 0.1 s with Ubuntu's CMake 3.28. It is not `mud`'s code: CMake 4.5.1 with Ninja alone does it, for a versioned shared library that a `POST_BUILD` step changes (here: strips), run 52590514556. But `mud` brings that CMake. `CMAKE_LINK_DEPENDS_USE_LINKER=OFF` cures it with Ninja 1.11 and not with the 1.13.2 that `mud` brings. It was there before (72 s on the 26th) and was not seen, because the second build of CMake was not timed.
Other second builds over a second: kvrocks 11 s, DuckDB 43, Librum 43, azerothcore 7, tdlib 5, ITK 3, Datoviz 3, Stellarium, QuantLib, cppcheck and UZDoom 2 to 3. Where CMake's was timed (DuckDB, Librum, azerothcore, Stellarium, UZDoom) it takes the same.

**Tests of the projects**, where both ran them: the same number pass, but for the two above, and ccache on Windows, whose tests skip themselves in the Visual Studio prompt that plain CMake was given. libarchive's and uncrustify's on Windows run past the fifteen minutes with both.

## The comparison itself

The sweep now also records whether a second `mud build` passes, times the second build of plain CMake, and runs the project's tests with it. `speed.yml` takes the projects to time.

# mudskipper Library Corpus

This directory contains the ranked 100-library dataset used to evaluate **mudskipper**'s dependency interception and zero-recipe build coverage. Ranks 1–50 form the M1 measurement corpus; ranks 1–100 are closed under required dependencies (`requires`).

- `libraries.toml` — 100 open-source C and C++ libraries with verified git tags, peeled commit SHAs, build-system metadata, CMake export/install details, dependency graphs, and lookup mechanisms.
- `name-map.toml` — `[find_package]` (145 entries) and `[repository]` (146 entries) maps derived from `libraries.toml` plus common mirrors and historical repository URLs seen in `FetchContent` declarations.

## Ranking methodology

We constructed a pool of **217** candidate open-source C and C++ libraries drawn from the top ports/recipes in vcpkg and Conan Center Index, top Homebrew and Debian library packages, and top-starred C/C++ library repositories on GitHub. Platform/system allowlist items (`Threads`, `OpenGL`, `OpenMP`, `X11`, `Wayland`, `ALSA`, `PulseAudio`, `PipeWire`, `EGL`, `GLX`, `udev`, `DBus1`, `xkbcommon`, platform SDKs) and build tools (`cmake`, `ninja`, `pkgconf`, `ecm`, etc.) were excluded.

Five independent empirical signals were collected on **2026-12-18**:

| Signal | Source | Snapshot / Date | What it measures |
|---|---|---|---|
| **vcpkg reverse-dependents** | `microsoft/vcpkg` (`ports/*/vcpkg.json`, 2,945 ports) | commit `97085b00efdb109e522b6a19ee6261358b3a7b31` (2026-12-18) | Distinct non-self ports depending on the library (excluding `host` tool deps; `boost-*` grouped into `boost`, `qt*` into `qt`). |
| **Conan Center Index reverse-dependents** | `conan-io/conan-center-index` (`recipes/*/all/conanfile.py`, 1,986 recipes) | commit `1eef390d2560b2bca4016b430415d213e0a6567c` (2026-12-18) | Distinct non-self recipes listing the library in `requires` or `test_requires`. |
| **Homebrew 365-day installs** | `https://formulae.brew.sh/api/analytics/install/365d.json` | 2026-12-18 | Total 365-day installs across macOS/Linux Homebrew users (summing versioned formulae such as `openssl@3` + `openssl@4`, `icu4c@78` + `icu4c@77`). |
| **Debian Popcon `sourcemax`** | `https://popcon.debian.org/sourcemax/by_inst` | 2026-12-18 (~299,143 reporting systems) | Maximum installed count across binary packages of each Debian source package. |
| **GitHub stars** | GitHub GraphQL API (`stargazerCount`) | 2026-12-18 | Direct developer adoption of the upstream GitHub repo (or official GitHub mirror for GitLab/Fossil/Savannah projects), capturing leaf/test/GUI/header-only C++ libraries not pulled as binary runtime dependencies. |

Each signal was normalized to `[0, 1]` via within-pool percentile rank (zero values score `0.0`; ties receive average rank) to eliminate scale skew between millions of distro installs and hundreds of package-manager dependents. Signals were grouped into three pillars:

- **Ecosystem centrality (`E`)** = `0.5 * pct(vcpkg) + 0.5 * pct(conan)`
- **Distribution installs (`D`)** = `0.5 * pct(brew_365d) + 0.5 * pct(debian_popcon)`
- **Direct developer adoption (`G`)** = `pct(github_stars)`
- **Composite score** = `0.50 * E + 0.40 * max(D, G) + 0.10 * min(D, G)`

Using `max(D, G)` as the primary reach channel prevents non-GitHub foundational C libraries (`bzip2`, `libtiff`, `gmp`, `cairo`, `fontconfig`) from being penalized for lacking GitHub stars, and prevents header-only / source-drop-in / unit-test C++ libraries (`imgui`, `stb`, `nlohmann-json`, `googletest`, `catch2`) from being penalized for low runtime distro counts.

### Closure under `requires`

Every library named in any entry's `requires` list must appear in `libraries.toml`. Walking the ranked candidate pool in descending score order and adding each library together with any missing transitive `requires` dependencies filled the 100 slots with the top 93 scored entries (including `gdk-pixbuf` at #93, also required by `gtk`) plus 7 transitive closure dependencies ranked #94–#100 by their own composite score:

- `imath` (#94, required by `openexr`)
- `fribidi` (#95, required by `pango` and `gtk`)
- `fast-float` (#96, required by `folly`)
- `libepoxy` (#97, required by `gtk`)
- `pixman` (#98, required by `cairo`)
- `leptonica` (#99, required by `tesseract`)
- `graphene` (#100, required by `gtk`)

## Verification procedure

Every entry was verified directly against upstream sources on **2026-12-18** (no build scripts were executed):

1. **`tag` and `commit`**: Obtained by running `git ls-remote --tags <repository>` and taking the peeled `^{}` commit SHA for annotated tags, selecting the latest stable release tag (excluding pre-releases and odd-minor GNOME/GStreamer development releases). Verified against `git rev-parse HEAD` after a shallow `--depth 1 --filter=blob:none --no-checkout` clone of each repository outside this workspace.
2. **Build systems, CMake fields, and dependencies**: Read directly from each repository's files at that exact tag (`CMakeLists.txt`, `cmake/*.cmake`, `*Config.cmake.in`, `*.pc.in`, `meson.build`, `configure.ac`, `Makefile*`, `.gitmodules`).
   - `cmake = "yes"`: Root `CMakeLists.txt` builds and installs the library directly from the repository (possibly needing standard library-only `-D*_TESTS=OFF` options noted in `notes`).
   - `cmake = "partial"`: Repository ships CMake files, but a bare root `cmake -S . && cmake --install` cannot succeed without subdirectory selection (`lz4`, `expat`, `xxhash`, `arrow`) or recursive git submodules (`boost`, `grpc`, `mbedtls`).
   - `cmake = "no"`: Upstream ships no CMake build.
   - `cmake_min_required`: Exact version from `cmake_minimum_required(VERSION ...)` (resolved through included version files for `opencv` and `jsoncpp`); omitted when `cmake = "no"`.
   - `installs_config_package`: `true` iff `cmake --install` installs a `<Name>Config.cmake`, `<name>-config.cmake`, or `.cps` file (`false` for all `cmake = "no"` entries; note `openssl`'s Perl `make install` generates `OpenSSLConfig.cmake` and is noted in `notes`).
   - `installs_pkgconfig`: For `cmake != "no"`, whether `cmake --install` installs `.pc` file(s); for `cmake == "no"`, whether upstream's primary build system installs `.pc` file(s).
   - `find_package_names` and `main_targets`: Verified from upstream `install(EXPORT ...)` / `*Config.cmake.in` files and CMake's shipped `Modules/Find*.cmake` modules.
3. **`vcpkg_port` and `conan_reference`**: Verified for exact directory existence against our local clones of `microsoft/vcpkg` and `conan-io/conan-center-index`.

### Verification completeness

- **Fully verified entries**: **98 / 100** (**48 / 50** in the top 50).
- **2 entries with honest `"unverified"` git tag/commit fields**:
  - `stb` (#35): Upstream repository (`https://github.com/nothings/stb`) publishes no release tags; `tag = "unverified"` while `commit` is the verified `HEAD` SHA (`21866938dc8288aec83f31bb02e655a0d3847cd7`) and all source/build facts were verified directly from that commit.
  - `gmp` (#36): Upstream uses Mercurial (`https://gmplib.org/repo/gmp`) with no official git repository, so `tag = "unverified"` and `commit = "unverified"`; all build-system and pkg-config facts were verified directly from the official `gmp-6.3.0.tar.xz` release tarball.
- Note on `mpfr` (#82): Tag `4.2.2` and peeled commit `eaa57b856d814af32f97d5e5eb129fb986235323` were verified via `git ls-remote --tags https://gitlab.inria.fr/mpfr/mpfr.git`; build files were inspected from the official `mpfr-4.2.2.tar.xz` release tarball because `gitlab.inria.fr` intermittently throttled anonymous git fetches.

## Summary statistics

### Top 50 (M1 measurement set) vs. All 100

| Metric | Top 50 | All 100 |
|---|---|---|
| CMake `"yes"` | **31** (62%) | **64** (64%) |
| CMake `"partial"` | **5** (10%) | **7** (7%) |
| CMake `"no"` | **14** (28%) | **29** (29%) |
| Installs CMake config package (`*Config.cmake` / `.cps`) | **35** (70%) | **70** (70%) |
| Installs pkg-config (`.pc`) | **44** (88%) | **87** (87%) |
| Header-only | **3** (6%) | **10** (10%) |
| Fully verified (tag + commit + build files) | **48** / 50 | **98** / 100 |

### Lookup mechanisms

Number of libraries using each dependency lookup mechanism (libraries may use more than one; libraries with no external lookups have `lookup_mechanisms = []`):

| Mechanism | Top 50 | All 100 |
|---|---|---|
| `find_package` | 30 | 52 |
| `pkg-config` | 18 | 35 |
| `find_library` | 20 | 37 |
| `vendored` | 9 | 13 |
| `ExternalProject` | 2 | 5 |
| `FetchContent` | 1 | 6 |
| `CPM` | 0 | 1 |
| *(none — self-contained)* | 11 | 29 |

### Key takeaways for M1

- In the **top 50**, **31 / 50 (62%)** have a root CMake build with install rules (`cmake = "yes"`), another **5 / 50** have partial CMake support (subdirectory root or required submodules: `lz4`, `expat`, `boost`, `grpc`, `mbedtls`), and **14 / 50 (28%)** have no upstream CMake build at all (Meson, autotools, Perl/custom configure, plain Make, or build-system-less drop-in sources).
- Almost every CMake library in the top 50 installs a CMake config package (**35** out of **36** CMake-capable libraries; only `brotli` lacks one, and `rapidjson` installs a variable-only config with no imported target).
- No library in the corpus yet ships a Common Package Specification (`.cps`) file at its latest stable tag as of December 2026.

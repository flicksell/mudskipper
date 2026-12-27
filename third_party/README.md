Sources of other projects, compiled into `mud` as they were released: no file here is changed. Each folder has its licence, and a release archive has them all but `doctest`'s in one file ([`licences.sh`](../.github/release/licences.sh)).

| Folder | What | Version | From | SHA-256 of that file | Licence |
|---|---|---|---|---|---|
| `bzip2` | the library, without its programs | 1.0.8 | https://sourceware.org/pub/bzip2/bzip2-1.0.8.tar.gz | `ab5a03176ee106d3f0fa90e381da478ddae405918153cca248e682cd0c4a2269` | bzip2-1.0.6 |
| `doctest` | the unit tests' framework | 2.4.12 | https://github.com/doctest/doctest/archive/refs/tags/v2.4.12.tar.gz | `73381c7aa4dee704bd935609668cf41880ea7f19fa0504a200e13b74999c2d70` | MIT |
| `miniz` | gzip and zip | 3.1.2 (its own `MZ_VERSION` says 11.3.2) | https://github.com/richgel999/miniz/releases/download/3.1.2/miniz-3.1.2.zip | `f0446d863f9c19926ad9483c523fdc42e42b8d4a6a431d27e09d49c79a140d9a` | MIT |
| `musl` | its licence only: the C library that the Linux release binaries are linked with, from Alpine's packages | 1.2.5 | https://musl.libc.org/releases/musl-1.2.5.tar.gz | `a9a118bbe84d8764da0ea0d28b3ab3fae8477fc7e4085d90102b8596fc7c75e4` | MIT |
| `nlohmann` | JSON | 3.12.0 | https://github.com/nlohmann/json/releases/download/v3.12.0/json.hpp | `aaf127c04cb31c406e5b04a63f1ae89369fccde6d8fa7cdda1ed4f32dfc5de63` | MIT |
| `tomlplusplus` | TOML | 3.4.0 | https://github.com/marzer/tomlplusplus/archive/refs/tags/v3.4.0.tar.gz | `8517f65938a4faae9ccf8ebb36631a38c1cadfb5efa85d9a72e15b9e97d25155` | MIT |
| `xz` | XZ Embedded, the decoder | commit 52f2742ffcc8e19ad8fed94c03b8b16337b28bd0 | https://github.com/tukaani-project/xz-embedded/archive/52f2742ffcc8e19ad8fed94c03b8b16337b28bd0.tar.gz | `971cb85cda03d4280c801671cf8f3fcbd7e1d194e90db6cc8fc4acc8f57a61dc` | 0BSD |
| `zstd` | Zstandard, the decoder | 1.5.7 | https://github.com/facebook/zstd/releases/download/v1.5.7/zstd-1.5.7.tar.gz | `eb33e51f49a15e023950cd7825ca74a4a2b43db8354825ac24fc1b7ee09e6fa3` | BSD-3-Clause |

`zstd/zstddeclib.c` is the decoder as one file: what the release's `build/single_file_libs/create_single_file_decoder.sh` writes. `nlohmann/LICENSE` is `LICENSE.MIT` of the same tag. The licence files of `musl` (`COPYRIGHT` there), `xz` (`COPYING` there), `doctest` (`LICENSE.txt`) and `miniz` are renamed or have other line ends.

To take a new version, replace the files with the release's own, and its row here with the new version, address and hash. What `mud` needs to be different is a compile definition in `CMakeLists.txt`, not an edit here.

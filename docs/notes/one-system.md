# What the tables for one system take out of `build.cmake`, 2027-01-01

A study of sixty projects (`no-cmake.md` in this folder) moved six of them from CMake to a `mud.toml` and a `build.cmake`. This note takes those `build.cmake` files again, now that `mud.toml` has tables for one system, `links`, `flags` and more kinds of source file ([manifest.md](../contracts/manifest.md), "Tables for one system"), and Visual C++ gets three flags by itself ([generated-cmake.md](../contracts/generated-cmake.md), "Visual C++"). Lines are counted without comments and empty ones.

| | Before | After | What went |
|---|---:|---:|---|
| ccache | 51 | **34** | Sources by system, `psapi` and `ws2_32`, definitions for Windows, `/utf-8`, `/Zc:__cplusplus`, `/Zc:preprocessor` |
| ninja | 38 | **22** | Sources by system, the manifest, flags and definitions for Windows |
| llama.cpp, CPU part | 81 | **66** | System libraries, `/bigobj`, a definition for each system |
| JoltPhysics | 22 | **17** | `-fno-rtti`, `/fp:fast` and the like, threads |
| uncrustify | 60 | **55** | The resource file, definitions for Windows, `/utf-8` |
| cmark | 17 | **17** | Half a line: `_CRT_SECURE_NO_WARNINGS` |
| All six | 269 | **211** | |

Five of the small projects lose more, by reading and not by a build: slop 3 to **0** and Craft 5 to **0**, which leaves both with `mud.toml` alone; FTXUI 9 to **3**, wasm3 8 to **3**, btop 15 to **7**.

The ports were not built again. `tests/e2e/test_systems.py`, class `Ports`, has the shape of ninja, ccache, uncrustify, JoltPhysics and llama.cpp in a few files each and builds them on every system of CI.

What is left in the six is what the study's other steps are about: files filled in with a version, tests that are scripts, checks of the platform, generated code, include folders of one target, and flags by processor.

## What each has in `mud.toml` instead

**ninja**

```toml
[build.windows]
defines = ["_CRT_NONSTDC_NO_DEPRECATE", "NOMINMAX"]
flags = ["/W4", "/wd4100", "/wd4706", "/wd4702", "/GR-"]

[lib.windows]
sources = ["src/*-win32.cc", "src/getopt.c"]

[lib.unix]
sources = ["src/*-posix.cc", "src/browse.cc"]

[bin.windows]                          # of [[bin]] ninja
sources = ["windows/ninja.manifest"]

[bin.unix]
defines = ["NINJA_HAVE_BROWSE"]

[test.windows]                         # of [[test]] ninja_test
sources = ["windows/ninja.manifest", "src/includes_normalize_test.cc", "src/msvc_helper_test.cc"]
```

**ccache**

```toml
[build.windows]
defines = ["WIN32_LEAN_AND_MEAN", "_CRT_NONSTDC_NO_WARNINGS"]
flags = ["/Zc:preprocessor"]

[lib.windows]
sources = ["src/ccache/util/winnamedpipeclient.cpp", "src/third_party/win32-compat/win32/*.c"]
defines = ["STATIC_GETOPT"]
links = ["psapi", "ws2_32"]

[lib.unix]
sources = ["src/ccache/signalhandler.cpp", "src/ccache/util/unixsocketclient.cpp"]

[test.windows]                         # of [[test]] unittest
sources = ["unittest/test_bsdmkstemp.cpp", "unittest/test_util_error.cpp"]

[test.unix]
sources = ["unittest/test_storage_remote_helper.cpp"]
```

**llama.cpp**

```toml
[build.windows]
flags = ["/bigobj"]

[build.macos]
defines = ["_DARWIN_C_SOURCE"]

[build.linux]
defines = ["_GNU_SOURCE"]

[lib.windows]
links = ["ws2_32", "userenv", "ntdll", "bcrypt", "advapi32"]

[lib.unix]
links = ["m", "dl", "Threads"]
```

**JoltPhysics**

```toml
[build.windows]
flags = ["/GR-", "/fp:fast", "/fp:except-", "/Zc:inline"]

[build.unix]
flags = ["-fno-rtti", "-fno-exceptions"]

[lib]
links = ["Threads"]

[lib.windows]
defines = ["JPH_FLOATING_POINT_EXCEPTIONS_ENABLED"]
```

**uncrustify**

```toml
[build.windows]
defines = ["_CRT_NONSTDC_NO_WARNINGS"]

[bin.windows]                          # of [[bin]] uncrustify
sources = ["src/uncrustify.rc"]
```

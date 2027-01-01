# What templates, test commands and include folders take out of `build.cmake`, 2027-01-01

[A study of sixty projects](no-cmake.md) ranks what still asks for a `build.cmake`. [one-system.md](one-system.md) took its first three steps out of the ports that the study made. This note takes those files again after the next three: files to fill in, how a test is run, and include folders and exclusions ([manifest.md](../contracts/manifest.md)). Lines are counted without comments and empty ones, in the ports as the study left them.

| | The study | After the tables for one system | Now | What went in this step |
|---|---:|---:|---:|---|
| cmark | 17 | 17 | **7** | The version header; four tests that are Python scripts |
| cJSON | 6 | 6 | **0** | The folder and the include folders of its tests, and the library that was linked whole into tests that include `cJSON.c` |
| FTXUI | 9 | 3 | **0** | Fuzzers and benchmarks among the sources |
| btop | 15 | 7 | **0** | The header with the commit and the compiler |
| ninja | 38 | 22 | **18** | Three files out of `src/*.cc`; every include folder emptied because of `src/getopt.h` |
| llama.cpp, CPU part | 81 | 66 | **54** | Tests with a model each, include folders of two tests, one version header |
| fineftp-server | 15 | 15 | **11** | The version header |
| yaml-cpp | 2 | 2 | **1** | Include folders of its test |
| JoltPhysics | 22 | 17 | **16** | The include folder of its test |
| uncrustify | 60 | 55 | **54** | One test that is a command |
| ccache | 51 | 34 | **34** | Nothing |

With these, cJSON, FTXUI and btop need `mud.toml` alone. `mud.toml` gets shorter as well, where it listed a table for each test: cJSON from 93 lines to 16, tabulate from 94 to 6.

The ports were not built again: the numbers are what the files have left after the lines that now do nothing are taken out. What they stand on is built on every system of CI, in a few files each: `tests/e2e/test_templates.py`, `test_test_commands.py` and `test_include_folders.py`, class `Ports`, have the shape of cmark's, btop's, fineftp-server's, cJSON's, llama.cpp's, ninja's, FTXUI's and yaml-cpp's.

## What they have in `mud.toml` instead

**cmark**

```toml
[[test]]
name = "spectest_executable"
script = ["python3", "test/spec_tests.py", "--no-normalize", "--spec", "test/spec.txt", "--program", "{bin.cmark}"]

[[test]]
name = "html_normalization"
script = ["python3", "-m", "doctest", "test/normalize.py"]
```

**cJSON**, all of its twenty-one tests

```toml
[[test]]
main = "tests/*.c"
sources = ["tests/unity/src/unity.c", "tests/unity_setup.c"]
include = ["tests/unity/src"]
folder = "tests"
```

**ninja**

```toml
[lib]
sources = ["src/*.cc", "!src/*.in.cc", "!src/status_test.cc"]
include = []
```

**btop** keeps `src/config.h.in`, in which two names of its own become CMake's: `@COMPILER@` is `@CMAKE_CXX_COMPILER_ID@`, and `@COMPILER_VERSION@` is `@CMAKE_CXX_COMPILER_VERSION@`. Its `@GIT_COMMIT@` is filled in as it stands, with the whole commit where it had the short one.

## What is left, and why

- **Checks of the platform and export headers** (cmark, ccache, uncrustify, fineftp-server): `#cmakedefine` and `generate_export_header()` stay in `build.cmake`, as the study says.
- **A version from `git describe`** (ccache, uncrustify) and a count of the commits (llama.cpp): `@GIT_COMMIT@` is the commit and nothing else.
- **Tests that need the build folder, or variables of the environment** (ccache, uncrustify): no word of a command stands for either.
- **Flags of one file or one processor, generated code, precompiled headers** (JoltPhysics, llama.cpp, ninja).
- **An include folder for one system** (fineftp-server): one project, so no key.

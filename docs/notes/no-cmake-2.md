# How far a project gets without writing CMake, the second time, 2027-01-02

[The first study](no-cmake.md) looked at sixty real projects and said for each whether it could be built from `mud.toml` alone, with a `build.cmake` beside it, or not at all. It ended with a list of eight things to build. All eight are in 0.1.2, and so are libraries of the machine and `mud install`. This note asks the same of the same sixty projects again, ports eight of them, and says what to build next.

`mud` is `main` at 4d8eb8a6, with the repairs under [Faults](#faults). The projects are at the commits of the first study.

## Result

Could the project be a pure `mud.toml` project today, building and running its tests on the desktop systems it supports, with its default options?

| | Small (20) | Medium (20) | Large or unusual (20) | All (60) | The first study |
|---|---:|---:|---:|---:|---:|
| **Yes, with `mud.toml` alone** | 13 | 0 | 0 | **13** | 5 |
| **Yes, with a `build.cmake`** of 1 to about 120 lines | 7 | 17 | 7 | **31** | 31 |
| **No** | 0 | 3 | 13 | **16** | 24 |

- **Two in three of the small projects need no CMake now.** Before, it was one in four. Eight moved: FTXUI, btop, slop, Craft, SimpleNES, tinyrenderer, cJSON and raylib-game-template.
- **Nothing larger does, and little can change that.** Each medium or large project has its own long rest: a generator, a list of tests, checks of the system. The `build.cmake` of a project that had one before is shorter by about a third.
- **Eight of the 24 that could not are possible now**, with a `build.cmake`: timg, xournalpp, keepassxc and Hyprland because of libraries of the machine, fastfetch, mosquitto and colmap because what filled their files has keys now, and doxygen because the first study judged it too hard ([below](#what-changed-in-the-judgement)).
- **The list of what to build next is short.** Six steps with two new keys and one new kind of table would bring the first row to 18. After that there is no step that frees more than one project.

### What changed in the judgement

The rules are those of the first study: default options, the project's own files unchanged, a `build.cmake` of up to about 150 lines, and its size counted without comments and empty lines. Three things to know when comparing:

- **doxygen was called impossible for its size**, twenty scanners and parsers. They are one loop of about twenty lines. It was possible before, at about 110 lines. Without it, the last row goes from 24 to 17 and not to 16.
- **Answers that are the same on every machine of one system count as known.** `HAVE_UNISTD_H` is true on macOS and Linux and false on Windows, so a project that passes it as a definition says so in `[build.unix]` and needs no check. Where it is a `#cmakedefine` in a header, the check stays. Six lines of ninja, and ten or more of stlink and fastfetch, go for this reason.
- **The estimates of the first study left out most tests.** Two could be held against a real port this time, cppcheck (40 lines) and julius (45), and both were too low for that reason. The estimates here count tests.

## The sixty

"Lines" is the size of the `build.cmake`. **Bold**: ported, now or in the first study, with what is left today. Others: estimated from the CMake files.

| Small | Before | Now | What is left in it |
|---|---:|---:|---|
| zopfli, md4c, lz4, spdlog, tabulate | **0** | **0** | |
| FTXUI | **9** | **0** | |
| btop | **15** | **0** | |
| cJSON | **6** | **0** | |
| slop | **3** | **0** | |
| Craft | **5** | **0** | |
| SimpleNES | 8 | 0 | |
| tinyrenderer | **4** | **0** | |
| raylib-game-template | **2** | **0** | |
| yaml-cpp | **2** | **1** | Another C++ standard for its test |
| wasm3 | **8** | **3** | The stack size on Windows |
| cmark | **17** | **6** | An export header, a definition for dev builds |
| timg | no | **6** | The version and its date from `git describe` and `git log` |
| ctre | **9** | **9** | Tests that only have to compile |
| fineftp-server | **15** | **11** | An export header, a header folder for each system |
| ninja | **38** | **13** | A script embedded in the program, one file compiled as another language |

| Medium | Before | Now | What is left in it |
|---|---:|---:|---|
| endless-sky | 40 | 12 | Tests that the game lists itself, a flag for release builds |
| stlink | 30 | 25 | `git describe`, linker flags of tests, tests judged by what they print |
| ccache | **51** | **34** | `config.h` with 40 checks, `git describe`, tests with variables |
| supertux | 60 | 40 | `config.h`, `git describe`, a precompiled header |
| flameshot | 70 | 45 | Qt's generators, translations, icon |
| wabt | 60 | 45 | `config.h`, sources written by a script, a second library |
| cppcheck | 40 | **CPPCHECK** | Sources rewritten by a script in release builds, 29 tests from a list, a precompiled header |
| uncrustify | **60** | **54** | `config.h`, five files written by scripts, tests that need the build folder |
| chocolate-doom | 70 | 55 | Five games with the same function names, `config.h` |
| julius | 45 | **JULIUS** | 36 tests from a list, an icon made by the build, the version |
| fastfetch | no | **FASTFETCH** | Texts and logos embedded as strings, the signature and the processor on macOS |
| libgit2 | 90 | 75 | `git2_features.h` with about 40 checks, the list of its tests written by Python |
| OpenRCT2 | 110 | 75 | Graphics packed by its own program, flags of single files |
| xournalpp | no | 80 | Five headers with checks, GTK's resources, translations |
| doxygen | no | 95 | Twenty scanners, files written by Python, a test for each of its files |
| keepassxc | no | 95 | Checks, Qt's generators, translations, application |
| mosquitto | no | 120 | Nineteen plugins, three libraries, tests in Python |
| transmission | no | no | Its Mac application alone: interface files, images, 30 languages, an extension of Finder |
| neovim | no | no | Lua run over every source file to write its headers, parsers fetched and compiled, its tests run by itself |
| mgba | no | no | Two front ends and three consoles, each with its own tools |

| Large or unusual | Before | Now | What is left in it |
|---|---:|---:|---|
| JoltPhysics | **22** | **16** | Instruction sets, a precompiled header |
| DirectXTex | 45 | 30 | Shaders compiled to headers, a precompiled header |
| lvgl | 50 | 40 | Test programs written by a Ruby script, flags of single files |
| llama.cpp, CPU part | **81** | **54** | Flags by processor, tests with a model file |
| Hyprland | no | 65 | Sixty protocols written by a generator, eight facts from git |
| WickedEngine | 100 | 70 | Instruction sets, precompiled headers, DLLs copied |
| colmap | no | 80 | CUDA, the libraries in its tree with flags of their own, the commit and its date |
| ogre, dolphin, ppsspp, obs-studio, krita, qgroundcontrol, mumble, opencv, dealii, gromacs, OpenBLAS, pico-sdk, bitcoin | no | no | See [below](#the-sixteen-that-cannot) |

PORTS

## What to build next

ROADMAP

### The sixteen that cannot

None of them is impossible in the strict sense: `build.cmake` is CMake, and can do what their files do. They fall in four groups.

| | Projects | What would make it possible |
|---|---|---|
| **CMake is what they give their users** | pico-sdk, deal.II, Krita, OBS, opencv, ogre | Nothing, and nothing should. A plugin of Krita is built with a function of Krita's CMake files. Without these files the project has no product |
| **Another program runs their CMake** | dolphin, ppsspp, qgroundcontrol | Gradle and Xcode would have to run `mud`. Only the desktop part is possible, and then the project has two builds |
| **The build is a program** | OpenBLAS, gromacs, mumble, bitcoin | Over 200 lines of `build.cmake` each. It works, and gains nothing: it is their CMake under another name |
| **Size alone** | transmission, neovim, mgba | 150 to 250 lines each. Possible today for who wants it. Transmission without its Mac application is about 70 |

For all sixteen, as the first study says, the answer is a CMake project that `mud` builds and whose libraries it takes over ([adopting.md](../adopting.md)).

FAULTS

# Size: what the source is made of, and what the faults were made of

`main` at `2e7baeec`, 2026-12-31. `src/` has 63,500 lines (51,900 without comments and blank lines), the tests 94,600.

**Short answer.** As a whole it is not bloated: nearly nothing is dead, 1.5% is written twice, and it is no larger than tools that do a comparable job. It is bloated in three functions, `Engine::ensure`, `build_package` and `regenerate`, which have 2,700 lines together, and in the many places that explain another program's error. Two faults in five were a wrong or missing sentence; most of the others were a machine or a state nobody had tried.

## Pure projects and existing CMake projects

Did existing CMake projects take most of the code and cause most of the faults? No.

| Part of `src/` | Lines | Share |
|---|---:|---:|
| Used only for an existing CMake project | 6,900 to 8,800 | 11 to 14% |
| Used only for a pure `mud.toml` project | 2,400 to 3,100 | 4 to 5% |
| Used for both | 51,600 to 54,200 | 81 to 85% |

- **What a pure project needs** is the last two rows: 54,700 to 56,600 lines. Existing CMake projects cost the first row on top.
- **The hook is mostly shared.** Of its 4,300 lines about 770 serve only a project's own CMake. The rest also runs for a pure project, because the libraries that `mud` builds are CMake projects, whose lookups it has to answer.
- **Where the CMake-project code is** (upper figures): `driver.cpp` 1,340, the hook 770, `wrapped.cpp` 760, `driver/adopt.cpp` 710, `engine.cpp` 650, `modules.cpp` 500, `cli.cpp` 380, and about 340 each in `gen.cpp`, `uses.cpp`, `open.cpp` and `cli/adopt.cpp`.
- **Effort.** Of all lines ever added to or removed from `src/`, about 15% were in this code: as much as its share of the source.

**How the line was drawn.** The end-to-end suite ran once on Linux with every start of `mud` recorded by the kind of project it was in, and every configure by what it configured. A line that ran for one kind only is that kind's. A line that never ran has the kind of the line before it in its function; a header has that of its source file. By hand: what only tests of `mud.toml` projects used in `deps`, `source`, `store`, `inspect`, `index`, `toolchain`, `util`, `spec`, `lockfile` and `intercept` counts as shared, since the libraries of a CMake project go through it too; so do `mud`'s own `pkg-config` and the small commands (`doctor`, `info`, `search`, `tree`, `completions`). The range is there because a few runs were recorded under the wrong kind: the ends are with them and with them taken out.

### The tests

| | CMake projects only | `mud.toml` projects only | Both, or neither |
|---|---:|---:|---:|
| End-to-end, tests | 246 | 516 | 201 |
| All tests, lines (rounded) | 19,300 (20%) | 22,800 (24%) | 52,500 (55%) |

Many of the 516 are about libraries, not about the project, and guard both kinds. Unit tests follow the module they test. Of the 19,300 lines, 6,700 are the sweep of real projects and the adoption checks.

### The faults

Each fault by where it can occur. The first row is what the second and third passes and the check of the guides led to; the second adds the first pass and the fixes between and after them; the third is the findings of the three correctness reviews of 24 and 25 December.

| | CMake only | Pure only | Either |
|---|---:|---:|---:|
| Second and third pass, guides (104) | 11 | 12 | 81 |
| All fixes since 27 December (198) | 32 | 14 | 152 |
| Correctness reviews (58) | 17 | 16 | 25 |

| Faults per 1,000 lines | CMake only | Pure only | Shared | All a pure project needs |
|---|---:|---:|---:|---:|
| Second and third pass, guides | 1.3 | 3.9 | 1.6 | 1.7 |
| All fixes since 27 December | 3.6 | 4.6 | 2.9 | 3.0 |
| Those and the reviews (256) | 5.6 | 9.8 | 3.4 | 3.8 |

Rates use the upper line counts; with the lower ones, CMake-only code has 7.1 in the last row instead of 5.6.

- **They are not why the count does not come down.** Faults of CMake projects alone were 21 of 86 in the first pass, 8 of 48 in the second and 2 of 40 in the third. What stays is shared: messages, networks, disks, compilers, damaged state.
- **They were harder while they lasted.** CMake projects have a sixth of the faults, but 12 of the 22 interactions between features and 9 of the 27 regressions. Moving one library's headers took four fixes, three of which corrected the one before.
- **The rates depend on where people looked.** The third review read only `mud.toml` projects, the first mostly the hook and the driver.

### Solved twice, once for each kind

| Decision | For the project's own CMake | For libraries |
|---|---|---|
| What a library file is called | `library_stem` (`driver/uses.cpp`), `link_name` (`driver/modules.cpp`) | `library_name` (`inspect/checks.cpp`) |
| Whether a path is in a folder | `open.cpp`, `uses.cpp`, `driver/adopt.cpp`, `modules.cpp` | `checks.cpp`, `probe.cpp`, `generate.cpp`, `fs.cpp`, `system_pkgconfig.cpp`, `toolchain.cpp` |
| Why a configure failed | `diagnose_configure_failure` (`wrapped.cpp`), `missing_dependency_help` (`driver.cpp`) | `failure_help`, `asked_by_module` (`engine.cpp`), `deps/failure.cpp` |
| Comparing runs of digits | `compare_digits` (`wrapped.cpp`) | `compare_numbers` (`spec.cpp`), the same code |

The first two disagreed, and are one function each now ([below](#the-three-rules-and-the-signs)).

## Code that never runs

All unit tests and the whole end-to-end suite, on Linux and Windows, Clang coverage:

| | Executable lines | Ran | By unit tests | By end-to-end tests |
|---|---:|---:|---:|---:|
| Linux | 41,858 | 89.1% | 70.2% | 78.6% |
| Windows | 42,246 | 88.0% | 70.2% | 76.2% |
| Both together | 43,211 | 90.9% | 71.7% | 81.8% |

3,916 lines never ran:

| Kind | Lines | |
|---|---:|---|
| Error paths | 2,138 | a file, a program or the network failed, or input was refused; no test reaches them |
| Other branches | 1,393 | nearly all pieces of one to three lines; the largest is 33 |
| macOS | 244 | not measured: only Linux and Windows ran |
| Killed or forked processes | 141 | they run, but end before they can record it |

The kinds were told apart by the text of the lines, so they are right to within some tens of lines, not exactly.

- **Errors without a test:** of 652 places that raise an error, 358 are reached by unit tests, 57 only by end-to-end tests, and **237 by none**. Most are in `engine.cpp`, `driver.cpp` and `source.cpp`.
- **The hook:** 2,301 of its 2,393 commands ran on Linux. No function in it is unused.
- **The largest untested piece** is in `manifest/edit.cpp`: 189 lines, most of them its own reader of quoted TOML keys and strings.

**Dead: about 50 lines.** From the linker's list of unreachable functions, each looked up in the whole source:

| Code | State |
|---|---|
| `Layout::hooks()` | nobody calls it |
| `lock_changes`, `put_locked`, `erase_locked` (`deps/plan.cpp`), `FileLock::held()`, `names::hook_file_stem` | only unit tests use them |
| `Profile::libstdcxx_debug` | in every build key, always false: only unit tests set it |

`mud update` uses `describe_lock_updates`, a second version of `lock_changes`; the unit tests of `lock_changes` test the one that does not run. Nothing was deleted: apart from one line, a test calls each.

## The same thing written more than once

A detector (PMD's CPD, 50 tokens) finds 921 repeated lines in the C++, 1.5%; at 75 tokens 500. Small helpers that are copied exactly are 330 lines: `ticked` is in 22 files, and lower-casing is written about 26 times. The size does not matter. What matters is that one rule has several versions:

| Rule | Versions | Do they disagree? |
|---|---|---|
| A path is inside a folder | 12, and one in the hook | **Yes.** `/p/..data/x` is not in `/p` for `uses.cpp` and `open.cpp`, and is for the others. A folder written `/p/` holds nothing for `checks.cpp` and `probe.cpp`. Only `driver/adopt.cpp` ignores case on Windows |
| The name of a library file | 3, and one in the hook | **Yes.** `libz.1.dylib` is `z.1` in the leak check and `z` in `uses.cpp`; `libz.dll.a` is `z.dll` and `z` |
| Folders of other package managers | 4 lists | **Yes.** `target.cpp` lacks `/home/linuxbrew/.linuxbrew`, which the other three have |
| A program holds a file (Windows) | 3 texts | **Yes**, in words: three pieces of advice for one situation |
| The command that installs a package | `util/distribution.cpp`, "the one place that knows them" | `platform_lacks_help` (`discovery.cpp`) has `dnf`, `yum` and `zypper` again |
| The settings of a library | the index's reader and the manifest's, about 200 lines alike | Not in the keys. The messages differ, and a new setting is an edit in about seven files |
| A legal CMake package name | 5, and one in the hook | **Yes.** Three refuse a name that starts with `.`, `+` or `-`, the others take it |
| Matching `*` and `?` in a file name | 2 | No |
| The build folder | 4 places put it together | No |
| The version of a tool | 3 | No, for the versions tools print today |

The first two were run on these inputs, the others read. None was seen to cause a fault in a real project. The first three are settled since ([below](#the-three-rules-and-the-signs)).

## Where the size is

Commits: of the last 300 that are no merges. Conflicts: all 336 merges done again; 141 had a conflict, 83 of them in `src/`, in 274 places.

| File | Lines | Commits | Merges in conflict | Places | What it does |
|---|---:|---:|---:|---:|---|
| `deps/engine.cpp` | 5,385 | 29 | 26 | 35 | Resolves, fetches, builds and records libraries; tools for recipes; `add`, `remove`, `update`: 7 concerns |
| `driver/driver.cpp` | 4,524 | 38 | 26 | 83 | State between builds, configure, build, `run`, `test`, `clean`, errors of CMake: 8 concerns |
| `intercept/mud-hook.cmake` | 4,282 | 15 | 9 | 17 | Answers every lookup of a configure: 1 concern, 19 sections |
| `inspect/probe.cpp` | 2,156 | 0 | 0 | 0 | What an installed library exports: 2 |
| `inspect/checks.cpp` | 1,961 | 5 | 1 | 1 | Whether a build took something from the machine: 3 |
| `source/source.cpp` | 1,570 | 5 | 3 | 3 | Fetches git and archives, fingerprints folders: 3 |
| `cli/cli.cpp` | 1,488 | 13 | 10 | 23 | Arguments, help, one function that runs all commands: 3 |
| `manifest/parse.cpp` | 1,479 | 3 | 5 | 6 | Reads `mud.toml`: 1 |
| `toolchain/compiler.cpp` | 1,469 | 9 | 3 | 5 | Finds and identifies compilers, Visual Studio, SDKs: 3 |
| `util/process.cpp` | 1,423 | 16 | 5 | 8 | Starts and ends programs, once for Windows and once for the rest: 2 |

**Is it a problem that so much is in three files? For two of them, yes.** `driver.cpp`, `engine.cpp` and the hook have 22% of the lines and 49% of the conflicting places. The hook is large and calm. `driver.cpp` alone has 30%, and `build_package` was changed by 22 of the 300 commits.

The longest functions, with the number of paths through each (cyclomatic complexity):

| Function | Lines | Paths | What it does |
|---|---:|---:|---|
| `Engine::ensure` | 1,094 | 297 | From a name to a built library: settings, source, key, the loop of configures, the build. About 9 steps in one scope |
| `build_package` | 917 | 272 | One build of a project: what is up to date, runtime and macOS target, declared libraries, errors, what is said. About 8 |
| `regenerate` | 668 | 196 | One configure: arguments, whether the cache is stale, run, explain the failure. 4 |
| `run_probe_pass` | 500 | 152 | Asks CMake what a package exports, and reads the answer. 3 |
| `execute` | 479 | 183 | Every command of the command line |
| `target_compiler` | 311 | 88 | What a toolchain file says |
| `Engine::build_commands` | 288 | 71 | Runs a recipe of commands |
| `discover_targets` | 264 | 67 | The passes of the probe |
| `build_probe_files` | 257 | 12 | Text of a CMake project |
| `Program::run` | 256 | 114 | `mud`'s own `pkg-config` |
| `adopt::status` | 250 | 101 | `mud status` |
| `Engine::inspect_entry` | 246 | 51 | Checks and records what was installed |
| `PcTranslator::translate` | 242 | 87 | A `.pc` file as a CMake package |
| `toolchain_file` | 227 | 55 | Text of a toolchain file |
| `usage` | 199 | 18 | Help texts |
| `search_first_text` | 183 | 13 | Text of CMake |
| `Engine::pin_declarations` | 179 | 55 | Pins what a project declares |
| `observe` | 176 | 45 | The configure of `mud init` |
| `update_dependencies` | 175 | 69 | `mud update` |
| `Engine::build_entry` | 173 | 39 | Builds and installs with CMake |

In the hook, `_mud_find_begin` (349) and `_mud_fetchcontent` (308) are as long.

### Other tools

Their own sources on 2026-12-31, tests in files of their own left out; Rust sources keep some tests inside.

| Tool, scope | Lines of code | Three largest files | Functions over 300 lines | Longest |
|---|---:|---:|---:|---:|
| `mud`, `src/` | 51,900 | 22% | 6 | 1,094 |
| Conan, client and server | 38,100 | 6% | 0 | 229 |
| vcpkg-tool, C++ | 65,500 | 15% | 4 | 514 |
| Meson, `mesonbuild` | 74,300 | 12% | 2 | 421 |
| Cargo, `src` and `crates` | 92,100 | 7% | 11 | 2,079 |
| uv, `crates` | 257,400 | 8% | 50 | 6,054 |
| CMake, only `find_package`, `FetchContent`, `ExternalProject`, `FindPkgConfig` | 15,200 | | | |

- **What `mud` does and they do not:** it answers the lookups of CMake code it did not write, checks each built library for what it took from the machine, and gives an existing project the store's libraries without a change to its files.
- **What they do and `mud` does not:** Cargo publishes packages and compiles by itself. vcpkg and Conan keep binary caches, and Conan has a server. Meson has a language, its own generator and many more languages and compilers. uv installs Python.
- **What it says:** the total is in the ordinary range. The shape is not: no C++ or Python tool here has so much in three files, or a function half as long as `ensure`. Languages differ, so the totals compare only roughly.

## What the faults were made of

198 faults in 106 commits, from the first, second and third pass, the check of the guides and the fixes between them. Each has one cause, given by reading the fix. Lines are the median that a fault's fix added to `src/`.

| Cause | Faults | Share | Lines |
|---|---:|---:|---:|
| A message or a document was wrong or missing | 82 | 41% | 10 |
| An assumption about the machine | 35 | 18% | 28 |
| A missing case in logic that exists | 32 | 16% | 40 |
| A regression from another change | 27 | 14% | 6 |
| Two features written apart | 22 | 11% | 18 |

- **Too much code?** Hardly: no fault was traced to dead code, and few to copies.
- **Too little design?** One quarter: the regressions and the interactions, 49 faults. Of the 100 commits that changed `src/`, 43 mostly correct lines that were at most three days old. In a repository two weeks old that is partly age, but it also says that features and fixes to the same functions were written at the same time.
- **The size of the problem?** The largest part: machines, networks and states, and the sentence to say when one of them fails. From pass to pass the severity fell and the share of messages rose, from 21% to 48% to 63%.
- **The fixes made it larger:** they added 5,600 lines to `src/` and removed 1,400.

**The three decisions behind most of them:**

1. **`mud` stands between the user and the machine:** it decides what belongs to the platform, brings its own CMake and Ninja, and says what to install. Every system with other folders, another loader or another package manager is a new case: 37 faults.
2. **`mud` hides what CMake, Ninja, compilers, curl and git print, and explains it by recognising their words.** Every wording it does not know is a fault, and it is done in about eight places: 34 faults.
3. **What one build leaves is trusted by the next:** the store, the state file, the kept cache. Every way in which it can be damaged, moved, shared or out of date needs its own check: 28 faults.

Next is the exchange of libraries inside a CMake project, with 20.

## What is worth doing

By value. None was done here. Items 1, 2 and 7 touch what every branch touches: after the open branches are merged.

| | What | Removes or prevents | Costs |
|---|---|---|---|
| 1 | Cut `build_package`, `regenerate` and `ensure` into their steps, with what they share in a struct | Half of the conflicts in `src/`; steps can be tested without a build | 2,700 lines moved, no change of behaviour; needs some days without other work on these files |
| 2 | One table of what other programs say (sign, meaning, advice), used by all | The class of the 34 faults: a new wording is one line and one test | About 8 places, some 600 lines |
| 3 | One function each for "inside a folder", "name of a library file" and "folders of other package managers" | The disagreements found here | About 15 places, 150 lines fewer; a changed answer in the leak check needs care |
| 4 | Let no two branches change the same long function; fix on `main` before the next feature | Part of the 27 regressions and 22 interactions | No code; less work side by side |
| 5 | Tests that make the n-th file operation, program or download fail | Finds what is wrong in the 237 untested errors | A switch in `util`, one test file |
| 6 | One reader for a library's settings, for the index and for `mud.toml` | 200 lines; a new setting in one place | Messages of the two change slightly |
| 7 | The state file in a module of its own, with one list of what makes a build out of date | Part of the 28 faults of trusted state; `read_state` and `write_state` were changed by 10 and 8 of 300 commits | About 400 lines moved |
| 8 | Test `manifest/edit.cpp`'s own reader of quoted keys, or use the library's | 189 lines that nothing checks, in code that writes the user's file | One test file |
| 9 | One header for the copied text helpers | 330 lines | Small, touches 30 files |
| 10 | Delete the dead lines, and point the tests of `lock_changes` at what `mud update` uses | 50 lines, a false sense of cover | Small; `libstdcxx_debug` changes every build key, so with the next `mud_abi` |

**Item 1 is done for all three.** In lines, before and after: `ensure` 1,109 and 60, `regenerate` 709 and 45, `build_package` 976 and 39. They call 12, 12 and 9 steps in order; the list is the comment above each. The longest steps have 104 lines (`prepare_configure`), 70 (`judge_build_dir`) and 73 (`build_own_programs`, `explain_failed_build`). What the steps share is a struct, `Job`, `ConfigureJob` and `BuildJob`, and a second one holds what belongs to one round of the loop: `Pass`, `ConfigureRun` and `BuildRound`. What the programs before and after print and leave behind is the same. How it was done, for the next long function:

- **Leave the blocks where they are.** The function comes first and its steps follow in their old order, so the diff can be read from top to bottom: with `git diff -w`, three quarters of the old lines of `ensure` are unchanged and five eighths of the other two's, and most others only got a prefix (`job.`, `pass.`).
- **Give a loop a struct of its own,** made again in each round. What one round leaves (a lock, the output of a configure) then ends with it, as the variables in the loop did.
- **A step says how it ended in what it returns:** nothing, "again" for what was `continue`, or a result for what ended the whole function early. Most steps of `ensure` can stop it; only four can finish it.
- **Put the variables into the struct first.** Most of what looked shared was used by one step only and stayed there.
- **Compare by program.** With the new prefixes taken off again, the old and the new function have the same statements and the same texts in the same order; a script shows the exceptions, which are few enough to read.

### The three rules and the signs

**Items 2 and 3 are done.** They did not make the program smaller: `src/` has 60,448 lines of C++ without comments and blank lines before, and 60,493 after. About 550 lines went and 650 came, a third of them comments, blank lines and the tables of signs. What is gone is the second answer to one question.

| Rule | Now | Input | Answers before | Now |
|---|---|---|---|---|
| A path is inside a folder | `path_inside` (`util/fs`), called in about 50 places | `/p/..data/x` in `/p` | no in `uses.cpp`, `open.cpp`, `install.cpp`, `pure.cpp`, `wrapped.cpp`, `cmake_files.cpp` and `driver/adopt.cpp`; yes in the others | yes |
| | | `/p` in `/p` | no in `driver/adopt.cpp` and for where a library comes from in `open.cpp`, yes elsewhere | yes |
| | | `/p/x` in `/p/` | no in `checks.cpp` and `probe.cpp`, yes elsewhere | yes |
| | | `C:/P/x` in `c:/p` on Windows | yes in `driver/adopt.cpp` and for the list of installed files, no elsewhere | yes |
| The name of a library file | `library_name` (`util/library_names`) | `libz.1.dylib` | `z.1` in the leak check, `z` in `uses.cpp` | `z`; the leak check takes `-lz.1` too |
| | | `libz.dll.a` | `z.dll` and `z` | `z` |
| | | `liblua5.4.a` | `lua5` in `uses.cpp`, which said `lua5.4` for `liblua5.4.so`; `lua5.4` in the leak check | `lua5.4` |
| | | `libcurl.lib` | `libcurl` without a folder, `curl` with one, both in `compare.cpp` | `curl` |
| | | `libm.sort.a` | `m` in the hook's judge of platform files, `m.sort` elsewhere | `m.sort` |
| Folders of other package managers | `package_manager_folders` (`util/distribution`) | `/home/linuxbrew/.linuxbrew` named by a toolchain file | part of the target's platform; the three others say it is the machine's | the machine's |

- **Not everything that looked like a copy was one.** What a linker has to be told to take one file (`link_name`: `z.1` for `libz.1.dylib`) is another question than which library a file is. Both are in `util/library_names`, side by side.
- **A `.dylib` does not say where its version starts:** `liblua5.4.dylib` is Lua 5.4, `libpng16.16.dylib` is version 16 of png16. Names from one are compared without the numbers at the end.
- **`path_inside` is asked for each file of a build,** so it compares text and normalises only a path that needs it. With 5,000 targets that link 50,000 libraries, `used_packages` takes 470 ms; with the copies it took 685, and with a first version that normalised every path 1,230.
- **The signs** are in `util/signs.hpp`: tables of what the system, curl and git, compilers and linkers, and CMake and Ninja print, each for one meaning. Where two places knew one thing by different words, both know all of them now: certificates that are missing (`curl: (77)`), a file that may not be written, a header that Clang wants in quotes, a symbol that no library has, a target that is not there.
- **Left where they are:** texts that are taken apart and not only recognised (pkg-config's lists, CMake's log, `: not found` of a shell), and words that one place alone reads.
- **Left in CMake:** the hook's and `mud-deps.cmake`'s own versions of the first two rules, which cannot call C++. A test compares the one in `mud-deps.cmake` with `library_name`; it leaves out every number at the end, also of a `.a`.

## How it was measured

- Coverage: [Linux and the hook](https://github.com/flicksell/mudskipper/actions/runs/53000530547), [Windows](https://github.com/flicksell/mudskipper/actions/runs/53001866578), [by kind of project](https://github.com/flicksell/mudskipper/actions/runs/53004076350). The workflows were temporary and are gone. The suites passed but for a test that refused the temporary workflow, and on Windows unit tests that saw a variable of the coverage runtime. With CMake traced, 16 groups of end-to-end tests failed, so the figure for the hook is a lower bound.
- macOS was not measured, nor the hook on Windows.
- The passes themselves counted about 150 faults. Their lists are not in the repository, so the faults here are those that a commit fixed.
- The causes and kinds of the faults are one reader's judgement. Another would move some, not the order.

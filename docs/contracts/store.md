# Store: the per-user folder

Status: Implemented (M1; the Windows parts in M2), on macOS, Linux and Windows.

## Location

`~/.mud` on macOS and Linux, `%LOCALAPPDATA%\mud` on Windows, or `MUD_HOME` when set. The path is turned into an absolute path with symbolic links resolved (`weakly_canonical`) and trailing slashes stripped, so paths recorded by CMake match `<home>` even when a parent folder (such as `/var` on macOS) is a symbolic link. Below it is called `<home>`. A value that a shell should have changed is an error: one with a quote in it, one that starts with `~/`, and on Windows one with `%NAME%`. On Windows a drive letter of a network share is kept, and a path on a share without one (`\\server\share\...`) is an error, for a project's folder too: `cmd.exe`, which CMake and Ninja start for each link, cannot have it as its current folder.

## Layout

```
<home>/
  tools/<tool>-<version>/       managed CMake and Ninja (M0)
  src/<name>-<source id>/       unpacked dependency sources. Read-only: never changed after unpacking
  src/<name>-<source id>.files  the files of that source, with their sizes ("After an interruption")
  src/<name>-<source id>.writes says that a build of that source writes into it ("Builds that write into their source")
  build/<name>-<key16>/         scratch build folder of one entry
  build/<name>-<key16>.hook/    what the hook reads and writes for that build
  build/<name>-<key16>.log      everything CMake and the build printed for it
  build/<name>-<key16>.source/  a private copy of the source, for a build that writes into its source
  build/<name>-<key16>.given/   as root: copies of the sources its configure is given
  store/<name>-<key16>/         install prefixes, one per built dependency: the entries
  locks/                        lock files
  projects/<path hash>          the id of the .mud/ mud made in one project, and that project's path (generated-cmake.md, "The `.mud` folder")
  resolved/                     recorded resolutions (interception.md)
  pins/<source hash32>          one file per pin of a lockfile that its repository confirmed, or that an index gave (lockfile.md, "What the repository is asked")
  toolchain/<text hash16>.cmake     toolchain files for dependency builds, named by their text
  toolchain/compilers.json          cached SHA-256 of compiler files (toolchain.md)
  hook/mud-hook-<id>.cmake      the hook, written from the binary
  index/<key16>/                the index fetched from one source: <commit>/ folders (the files `mud` reads, at their paths), `current`, `attempted` (index.md)
  pkgconfig/                    the empty and the system .pc folders, and bin/pkg-config, mud's own (interception.md)
  downloads/<algorithm>-<hash>  files a configure downloads with a hash, fetched once and given to it (interception.md, "Downloads during a configure")
```

- `<source id>`, `<key16>` and `<profile key16>` are the first 16 hexadecimal characters of a SHA-256. Folder names stay short because Windows limits paths to 260 characters.
- `<name>` is the `mud` package name. A version is never part of a folder name.
- Everything under `build/` is safe to delete at any time. Deleting `src/`, `resolved/` or `downloads/` costs a fetch or a configure later and changes no result. Deleting `pins/` makes the next build ask the repositories about its lockfile's pins again. The sources are read-only, so on macOS and Linux `rm -rf` cannot delete them until `chmod -R u+w <home>/src` gives write permission back. Deleting an entry under `store/` makes the next build that needs it build it again.
- `mud` never deletes an entry by itself. Collecting unused entries is not in milestone 1. Only `mud clean` deletes some: those built from a `path` source of the project ("Path sources" below).

## Sources

| Source | Pinned by | Fetched with |
|---|---|---|
| `git` | The full 40-character commit SHA | `git` |
| `url` | The SHA-256 of the archive | `curl`, then unpacked by `mud` itself |
| `path` | Nothing: the folder as it is at each build | Not fetched ("Path sources" below) |

Pinning turns what a manifest or an index entry asks for into exact content:

- A `tag` or `branch`, or no ref at all (the remote's default branch), is resolved to a commit with `git ls-remote`. An annotated tag resolves to the commit it points at.
- A `rev` is the commit and must be the full 40 characters.
- This happens once, when the lockfile entry is created, and again only on `mud update` ([lockfile.md](lockfile.md)), or when a `FetchContent` declaration of the project names another ref ([wrapped.md](wrapped.md)).

The **source id** is the first 16 characters of the SHA-256 of the *source identity*: `git+<url>#<commit>` or `url+<url>#sha256=<hash>`. For a source that the index changes ([index.md](index.md), "Patches and files"), `&changes=<hash>` follows, the SHA-256 of the names and SHA-256 of its patches and files, in order. What was asked for (the tag) is not part of it. For a `git` source the hash starts with a line that says how it is checked out, now `3` (step 2 below): when `mud` changes that, every git source gets a new folder and is fetched once more, and the old one is not used again.

Fetching a pinned source into `src/<name>-<source id>/`:

1. Take the lock `locks/src-<name>-<source id>.lock`. If the folder exists once the lock is held, use it.
2. **git:** fetch exactly that commit, without history where the remote allows it, and check it out ("The same bytes on every machine" below). The checked-out commit must be the pinned one, or the fetch fails. Then the submodules the package's `submodules` setting names are fetched (below); none by default. Every `.git` folder is removed.
   **url:** download the archive; a SHA-256 other than the pinned one deletes the download and is an error. What it is comes from its first bytes, never from its name: a zip archive (a NuGet `.nupkg` is one, and NuGet's URLs name no file), or a tar archive, plain or compressed with gzip, bzip2, xz or zstd; anything else is ``unsupported archive type``. `mud` unpacks it in its own process, the same on every system, into a new empty folder beside the target (`<dest>.unpack-<random>`), which is moved into place only when all is well and else removed ("Unpacking" below). When the archive holds a single top-level folder and nothing else, that folder's contents become the source root, and its links are checked again against that folder: a link is judged where it finally is, so `top/up -> ..` is refused.

   An entry name is read as Windows reads a path, on every platform, so that what could lead out of the folder is refused everywhere (`:` and Windows device names, which are ordinary names on Linux and macOS, are refused on Windows only): `/` and `\` both separate parts, and a part ends without its trailing dots and spaces. Refused: an absolute path (`/x`, `\x`, `\\server\share`), a zero byte, a `:` anywhere (a drive, `C:x`, or a data stream, `file:stream`), a part `..`, a part of dots and spaces only other than `.` (`.. `, `...`), and a part named after a Windows device (`CON`, `PRN`, `AUX`, `NUL`, `COM0`–`COM9`, `LPT0`–`LPT9`, the same with a superscript 1 to 3, `CONIN$`, `CONOUT$`; with or without an extension, in any case).

   **Unpacking.** No other program is run, because what `tar` or `cmake -E tar` does with an entry (a hard link to a file outside, content for a link) differs between systems and is done before anything can check it. What keeps every write inside the new folder is the order of the work, not a list of tricks to look for:

   - Folders and files are written first, into a folder that holds no link of any kind, under names checked as above. So no name leads elsewhere.
   - A hard link becomes a file of its own: a copy of an earlier entry of the same archive. One to anything else is an error. No hard link is ever made, so nothing outside can change with a file that was unpacked.
   - Symbolic links are made last, after everything else is written, and nothing is written after them. One that is absolute, or that leads outside, is an error, and so is one with a name that another entry uses as a folder. On Windows, one the user has no right to make is left out. A zip archive's are those of its entries that Unix mode bits say are links; GitHub's archives of a repository with links have them.
   - A device, a named pipe, a sparse file or an entry of any other kind is an error. The `._<name>` files in which macOS' `tar` keeps extended attributes are left out.
   - Files get their executable bits and their time, and never write permission for others.
   - The finished tree is then read again: it may hold files, folders and symbolic links that stay inside it when followed, and nothing else (on Windows, no other reparse point).

   **How much it may unpack to.** The hash of an archive is checked before it is unpacked, but a `url` in a cloned project brings its own hash, and a small archive can fill a disk. So what is unpacked is counted before it is written, every copy a hard link becomes too, and unpacking stops, with nothing left behind, at

   - 20 GB in all;
   - 2,000,000 entries;
   - 250 times the size of the archive, once more than 64 MB is unpacked;
   - a name or a link target of more than 4096 bytes.

   These are far above any library's: source code packs to between a third and a tenth of its size. `MUD_UNPACK_LIMITS=off` takes the first three away for an archive that is trusted; the error's help says so. The archives of the CMake and Ninja that `mud` downloads are under the same limits. How large a download may be is not limited.
3. **Patches and files** that the index has for this version of the library ([index.md](index.md), "Patches and files") are applied: each patch with `git apply`, in the order of their names, then the files.
4. The work is done in `src/<name>-<source id>.tmp-<pid>/`. The list of its files goes to `src/<name>-<source id>.files`, and the folder is renamed into place last. A source folder therefore exists complete or not at all.
5. Still under the lock, write permission is taken from every file and folder of the source folder, and from the folder itself (on Windows the read-only attribute is set on each). A source folder that exists but is not read-only was unpacked by an older `mud`, or was changed since: it is deleted and fetched again. So is one that lacks a file of its list, or has it with another size, with a warning ("After an interruption").

Rules that follow:

- Fetch and resolve errors name the dependency in back-ticks and include the URL ([cli.md](cli.md), "Dependency errors").
- **`git` must be installed** for a `git` source. When it is not, the error's help is the platform's install command. Building a project whose sources are already in `src/` needs no `git`.
- **A git source is verified by construction**: the commit names its own content. An archive is verified by its hash.
- **Submodules are fetched only when asked for** (below).
- **The same bytes on every machine.** What is in `src/` follows from the commit alone, and from the index's patches and files when there are any: its committed bytes, with the line ends that the source's own committed `.gitattributes` files ask for (`text`, `eol`), and nothing that the machine or the user's git settings say.

  | What asks | What happens |
  |---|---|
  | `eol=crlf` in the source's `.gitattributes`, for a text file | The file gets `\r\n`, on every system. `cmd` misreads a longer batch file with `\n` ("The system cannot find the batch label specified") |
  | `text`, `text=auto`, `eol=lf`, `-text`, `binary` there | The file as it was committed: git writes the line ends it holds (`core.eol=lf`), on Windows too |
  | `core.autocrlf`, `core.eol` of the user or the system | Nothing: `mud` sets `core.autocrlf=false` and `core.eol=lf` |
  | The user's and the system's attributes files, `attr.tree`, `GIT_ATTR_SOURCE` | Nothing: `core.attributesFile` is the null device, `GIT_ATTR_NOSYSTEM` is set, and the attributes are read from the commit itself |
  | `filter`, whoever sets it | Nothing runs: a filter is a program of the machine, set up in the user's settings |
  | `ident` | `$Id$` stays as it was committed |
  | `working-tree-encoding` | The committed text, which is UTF-8: what an encoding gives depends on the `iconv` git was built with (the byte order of `UTF-16`) |
  | `export-subst`, `export-ignore` | Nothing: they are for `git archive`. An archive of the same commit can therefore differ from its checkout |

  `filter`, `ident` and `working-tree-encoding` are switched off by a line `* -ident -filter -working-tree-encoding` in the repository's own `info/attributes`, which wins over every `.gitattributes`. On Windows a symbolic link is a text file with its target, as in a git without the right to make links, for every user there.
- **Git LFS is not fetched.** It is a filter, and what it brings is not in the commit. A file kept in LFS is the short pointer text that was committed, on every machine, whether `git-lfs` is installed or not. For a source that is not an index package's, `mud` warns when it fetches one with such a file; when a configure, build or install of any package fails and its source has one, the error's help names it. A library that needs those files to build has to be taken from an archive that holds them (`url`).
- Because `.git` is removed, a library that asks git for its own version gets no answer, as it would from a release archive. `GIT_CEILING_DIRECTORIES` ([interception.md](interception.md)) stops it from finding a repository further up.
- `file://` URLs work for both kinds. The tests use them.
- Windows: `git` is not part of the system there. `mud` runs the `git` on `PATH` (Git for Windows), as elsewhere; when there is none, the help is `winget install Git.Git`.

### Running git

`git` obeys the configuration of the repository it works in, and that can name programs for it to run (`core.fsmonitor`, `core.sshCommand`, a credential helper, hooks). A project or a source can bring a repository: a whole `.git` in an archive, or a bare one committed as ordinary files, which `git` takes for the repository of the folder it is in. So every `git` that `mud` starts is made by one function (`util/git.hpp`; a unit test finds any other), which

- names the repository (`GIT_DIR`, `GIT_WORK_TREE`), or that there is none (`clone`, `ls-remote`), so that `git` never looks for one from the current folder up. What `mud` fetches into is a repository it has just made, with no template;
- sets, above every configuration file, no hooks, no `core.fsmonitor`, no pager, no external diff, no attributes file of the user or the system, no submodule recursion, `safe.bareRepository=explicit`, long paths, and the same files whatever the settings ("The same bytes on every machine" above);
- allows the protocols `file`, `git`, `http`, `https` and `ssh`, unless the user sets `GIT_ALLOW_PROTOCOL`, and in a repository `mud` did not make none at all, nor a credential helper;
- never waits for a password.

`git apply` patches a source that is no repository: it runs in the staging folder with none named, since inside a repository it would pass over the files that are not of that repository. It gets `core.symlinks=false`, so that no patch can make a symbolic link.

The user's own configuration, such as a credential helper or `core.sshCommand` in `~/.gitconfig`, applies as usual.

### Builds that write into their source

A source folder is shared by every build of that source, whatever its options, profile or dependencies, and by builds of other keys that run at the same time. A build that wrote into it (a generated header, zlib's rename of `zconf.h`, an in-source configure) would change every later build of the source, under keys that do not say so. That is why it is read-only (step 5 above), and the reason for each rule here:

- **A refused write starts the build again in a copy.** When a configure, build or install step of a CMake build, or a step of a `commands` recipe, fails and its log shows a refused write (`Permission denied`, `Read-only file system`, or Windows' `Access is denied`), `mud` prints `Copying the source of <label>, which its build writes into` and starts the build again, once, from configure, in a private copy: `build/<name>-<key16>.source/`, made under the entry's lock. The copy is cloned where the file system can share blocks (`clonefile` on APFS, `FICLONE` on Btrfs and XFS) and copied file by file elsewhere; every file in it is writable and keeps the modification time it has in the shared folder, because `make` compares them (an autotools build whose `configure` looked newer than its `aclocal.m4` would run `aclocal` again). CMake's `-S` (with `subdir`) and a recipe's `{source}` name the copy; the shared folder is not touched. A failure in the copy is reported as any failure is.
- **Remembered per source.** When a build in a copy that followed a refused write succeeds, `src/<name>-<source id>.writes` is written, and every later build of that source starts in a copy, with no failed attempt first.
- **The copy is scratch.** It is removed with the build folder: when the build succeeds, and at each new pass of the discovery loop (the next pass copies again). A failed build keeps it for inspection.
- **What the refused attempt left is removed.** Before the build starts again, its build folder is removed, including what it copied there from the read-only source (`cp -R`, CMake's `file(COPY)`), which keeps the read-only permission. Wherever `mud` removes a folder (a build folder, a private copy, a source, an entry, a staging folder, the project's `.mud`), it gives write permission back to what is inside first when the removal is refused, so read-only files and folders do not stop it on any system. Links inside are removed, not followed.
- **The shared folder stays as unpacked.** What the build installs is compared with the shared folder (the installed-files check does not scan an installed file that is an unchanged copy of a source file), so that comparison is with the source as it was fetched, never with what a build made of it. The hook answers `FetchContent` with the shared folder.
- **`commands` recipes.** A recipe that configures from its build folder (`sh {source}/configure`, run in `{build}`) never writes into its source: an autotools build out of the source tree works with a read-only source, which is what `make distcheck` checks. A recipe that builds inside its source (`cd {source} && ./configure`, `make -C {source}`), or copies its source and then writes into the copied folders (a copy keeps the read-only permission), is refused its first write and runs in a copy from then on.
- **`sources` builds** compile the listed files where they are and write their `CMakeLists.txt` elsewhere; they are never copied.
- **Root always builds in a copy.** A missing write permission does not stop root on Linux or macOS, so a refused write never happens there: when `mud` runs as root (as in many containers), every build other than a `sources` build starts in a copy, with no status line. The sources a configure is given to use itself are copied too: for the project (a declared library built with it, or content it populates) into `.mud/src/<profile>/<name>-<source id>/`, once, which `mud clean` removes; for a library (`vendor`, and content it populates) into `build/<name>-<key16>.given/`, removed with its build folder.
- **Limits.** On Windows the read-only attribute protects the files of a source but not its folders: a build can still add a file to a source folder there. A build that gives itself write permission back (`chmod`) is not stopped: read-only sources guard against builds that write into their source by accident, not against a hostile build, which runs as the user and could change anything the user can. Vendored sources (`vendor`) are read-only too, and are copied for root only: for another user a vendored library that writes into its source fails with the refused write. As root, `<name>_SOURCE_DIR` of a library that `mud` answers from the store names the shared folder, which a project's CMake could then write into.

### Submodules

The `submodules` setting of a manifest dependency or an index entry ([manifest.md](manifest.md), [index.md](index.md)) says which git submodules are fetched with the source:

| Value | Fetched |
|---|---|
| not set (the default) | none |
| `["third_party/grpc-proto", ...]` | the submodules at those paths of the pinned commit, each without its own submodules |
| `true` | every submodule of the pinned commit, and theirs, recursively |

- A path is relative, with `/`, without an empty, `.` or `..` part, and of letters, digits and `_ . + - @` only. Listing a path matters for libraries such as gRPC, whose many submodules are mostly libraries that the store already provides.
- It needs a git source. With a `url` source, in the manifest, the index, or after combining them ([index.md](index.md)), it is an error (exit 2).
- **Pinned by the commit.** Each submodule is checked out at the commit that the parent's tree records for it (its gitlink), and the checkout must be that commit, as for the parent. The parent's commit therefore pins every submodule's content, the lockfile's source string stays as it is, and a lockfile written for a dependency without submodules keeps verifying unchanged.
- **Part of the source.** The source identity of a git pin with submodules is `git+<url>#<commit>&submodules=<path>,<path>` with the paths sorted, or `&submodules=*` for `true`; without submodules it is unchanged. So a different `submodules` setting is a different source folder and a different build key.
- Each submodule is fetched like the parent: the commit alone at depth 1, falling back to a fetch of all branches and tags when the remote does not serve an unadvertised commit; into the same staging folder, under the same source lock. Its `.git` folder is removed.
- Its URL is the one `.gitmodules` of the pinned commit gives. A relative URL (`./x`, `../x`) is resolved against the parent's URL as git does: each `../` drops one path part. A URL with a `::` transport is refused, and so is a local path or `file:` URL under a parent fetched from a host.
- A listed path that is not a submodule of the pinned commit is an error that names it; the help lists up to ten paths that are. A submodule with no URL in `.gitmodules` is an error that names it.
- A submodule is never fetched through a symbolic link of the parent's checkout: a path whose folders include a link is an error that names it.

- **A failure that a missing submodule caused** says so. When a configure, build or install fails and a submodule of the source was not fetched (its folder is empty), the messages of the failed step are read: CMake's errors and what follows a command that failed, not the commands. The error's help names the submodule and `submodules` when a message names its folder or a path in it, or says that a header is missing while the failed command searches that folder for headers (not for a header without an extension, which is the standard library's); and says to list those the library needs when a message speaks of submodules without naming one. Otherwise the help does not mention submodules: a source that has some fails for other reasons too.

### Path sources

A `path` dependency ([manifest.md](manifest.md)) is a folder on this machine. It is not fetched and not copied: nothing goes into `src/`, and the build reads the folder where it is. Its entry is built into the store like any other, under a key whose source identity is `path+<absolute folder>#<fingerprint>`, so two projects that name the same folder share one entry, and a change to the folder builds a new one beside the old.

- **The fingerprint** is the SHA-256 of one line per file under the folder, sorted: its path relative to the folder, its size and its modification time (a symbolic link: its target, not followed). Folders and files whose name starts with `.` (`.git`, `.mud`, editor files) are skipped, and so is every subfolder holding a `CMakeCache.txt` (a build folder of the library's own). Contents are not read and `.gitignore` is not consulted: a build folder that is neither hidden nor holds a CMake cache, or a file the library's build writes into its own tree, makes it rebuild every time.
- **When it is computed.** At each build that resolves the graph, and at each `mud build` before the fast path: the project's `.mud/state.json` holds the fingerprint of each path source, and a change is a regeneration ([generated-cmake.md](generated-cmake.md), "Regeneration"). Metadata only, so the cost is one walk of the folder: on a 10,000-file folder, a build with nothing to do took 0.25 s against 0.06 s without it (an Apple laptop, warm file cache). Hashing contents would read every file at every build.
- **Where it builds.** The build folder is `build/<name>-<key16>/` as for any source; only the sources are the folder itself. The folder receives nothing: a native `mud` project's generated files go to `build/<name>-<key16>.src/`.
- **Files beside the folder.** A build may read files the fingerprint does not cover: one it reaches through `../` (a `common.cmake` two libraries share), or one in a hidden folder. After a configure, `mud` reads from the `build.ninja` CMake wrote every file the build starts from: what the configure read (`include`, `configure_file`, a `find_package`'s files, `CMAKE_CONFIGURE_DEPENDS`), the sources, and what custom commands depend on. Each that lies outside the folder, or in what the fingerprint skips, and is not the store's, the toolchain's or the platform's, is a member of `machine` in the key, by the hash of its content ("Libraries of the machine" below), and so is compared at every use, also by a project with nothing else to do. A change to one builds the library again; changing it back uses the earlier build. A file that only a CMake build started by the library's build reads (`ExternalProject`) goes into `nested_machine`, where a change is an error that says what to delete; `mud clean` does it.
- **What it does not notice.** A file rewritten with the same size and its old modification time (in the folder). Of the files beside the folder: a header a compiler finds there without CMake naming it, a file read with `file(READ)`, `file(STRINGS)` or a script a configure runs (unless it is in `CMAKE_CONFIGURE_DEPENDS`), a `file(GLOB)` there that finds a new file, one that was not there before, and everything a `commands` recipe or a configure with `CMAKE_SUPPRESS_REGENERATION` reads.
- **`mud clean`** is the answer to those. It deletes the entries that this project's builds used and that were built from a `path` source, and those built against one, in every profile, and prints ``Removing the store's build of `<name>` `` for each package. The next build builds them again. Entries of index, `git` and `url` packages stay: what they were built from cannot have changed. Another project that shares such an entry builds it again too, or uses the new one.
- The leak check ([interception.md](interception.md), "Leak checks") treats the folder as the package's source folder.
- **A link.** A `path` that is a symbolic link (or passes through one) is the folder it leads to: the absolute folder in the source identity is the resolved one, so a link and the folder's own name share one entry, and the repository check of [lockfile.md](lockfile.md) is made on the resolved folder. `mud` writes nothing into the folder, so following the link cannot write anywhere it should not. Links inside the folder are fingerprinted by their target and not followed: of what lies behind a linked subfolder outside the folder, only an edit of a file the build starts from is noticed ("Files beside the folder" above).

## Locks

All locks are exclusive file locks held by the process (`util/filelock.hpp`): the operating system releases them when the process ends, however it ends. Lock files are never deleted.

| Lock | Held |
|---|---|
| `<project>/.mud/lock` | For the whole of `build`, `test`, `add`, `remove` and `update`, for `clean` only if `.mud` already exists, and for the build half of `run` (released before the program starts) |
| `<home>/locks/src-<name>-<source id>.lock` | While that source is fetched |
| `<home>/locks/index-<key16>.lock` | While the index is fetched from one source ([index.md](index.md)) |
| `<home>/locks/tool-<name>-<version>.lock` | While `mud`'s own CMake or Ninja is downloaded |
| `<home>/locks/<name>-<key16>.lock` | For one pass of the discovery loop under that key and, when that pass is the last, until the entry exists or its build has failed |

- A process that has to wait prints one status line saying what it waits for ([cli.md](cli.md)), then waits without a time limit.
- **What a process runs under a lock ends with it.** A `mud` that is killed (`SIGTERM`, `SIGKILL`, the Task Manager) would leave its Ninja, CMake, git or curl running, and the lock free: a step of the old build could then write its output over that of the next one, which nothing would notice. So the lock is free only once the program is gone (`util/process.cpp`, `Keeper`). On Linux and macOS a copy of `mud`, which has the locks too, waits beside each program that is run while a lock is held; when `mud` is gone it sends the program `SIGTERM`, on which Ninja ends its steps and deletes what they had half made, waits for its end, and ends. The copy is made first, and the program's process tells it its number before it becomes the program, so there is no instant at which a killed `mud` leaves a program that the copy does not know. On Windows the program is in a job that ends with `mud`. The program itself never gets the lock, since what it leaves running (the server of a compiler cache) would keep it. The program of `mud run` runs under no lock and is left alone. Not covered: a `mud` and the copy killed together (`killall -9 mud`), and what a program other than Ninja had started itself.
- A process holds at most one entry lock at a time: it releases `D`'s lock before it builds a dependency of `D`. Two processes therefore cannot wait for each other. The one exception: a build for another system keeps its lock while programs of the same library are made for this machine ([toolchain.md](toolchain.md), "Programs that run on this machine"), which takes locks of builds for this machine only, and those never wait for one for another system.
- Two processes that need the same entry build it once. The second waits, finds the entry and uses it.

## Build key

The key identifies one build of one package. It is the SHA-256 of this object, serialised as JSON with sorted keys and no whitespace:

```json
{
  "mud_abi": 20,
  "name": "libpng",
  "source": "git+https://github.com/pnggroup/libpng#<commit>",
  "settings": { "build": "cmake", "subdir": "", "find": ["PNG"], "module_only": [], "components": [],
                "aliases": {}, "find_variables": {}, "deps": [] },
  "options": { "BUILD_SHARED_LIBS": "OFF", "BUILD_TESTING": "OFF", "PNG_SHARED": "OFF" },
  "vendor": {},
  "tools": {},
  "generated": {},
  "profile": "<profile key>",
  "deps": { "zlib": "<zlib's build key>" },
  "given": { "zlib": { "targets": ["ZLIB::ZLIB"], "urls": ["github.com/madler/zlib"], "in_tree": false, "populate": "" } },
  "trimmed": { "PNG_TESTS": "OFF" },
  "machine": { "/usr/lib/x86_64-linux-gnu/libm.so": "sha256:<first 16>" }
}
```

An entry is used again when its key is the same, so whatever a build depends on is in the key, or is checked when the entry is used, or is named below with the reason why it is neither. Two projects that need the same build share one entry. A different option, compiler, SDK, CMake version or dependency build gives a different entry.

A build for another system that runs programs of its dependencies on this machine has one member more, `"host_programs": { "protobuf": "<its build key for this machine>" }` ([toolchain.md](toolchain.md), "Programs that run on this machine"). No other build has it. The programs of its own that it runs are not in the key: they come from the same source and settings, and what they write is taken to be the same whichever compiler of this machine made them.

**How the key is computed.** `KeyInput` (`store/store.hpp`) holds the values a dependency is built from, and the engine builds from those same values. `store/key.cpp` turns it into the object above. It takes `KeyInput`, the settings and each recipe apart by all of their fields, so a field added to one of them does not compile until it is put into the key, or left out on purpose with the reason beside it. `tests/unit/store/key_test.cpp` lists every field with a change to it, and fails when the key does not change with one that is not listed as left out.

**`mud_abi`** is bumped whenever a change to `mud` alters how dependencies are built or what the key holds. That invalidates every entry: each dependency is built once more, at the next build of each project that uses it, and the old entries stay in `<home>/store` until the user deletes them. The first build of a profile that had libraries says so in one line (`Using mud 0.2.0, which builds libraries in another way than the version before: each is built once more, unless it has been already`): `.mud/state.json` has the number they were built with, for each profile. `2` came with the members `settings`, `given`, `generated`, `tools` and `machine`; `3` with git sources checked out as they were committed, with files beside a path source in `machine`, and with what `$VULKAN_SDK` holds; `4` with git sources that have the line ends their own `.gitattributes` asks for; `5` with the folders of the dependencies first for the linker and alone for pkg-config, since an entry built before may hold what a program linked with the machine's copy wrote, and with find commands that give their result to a variable that was set before them, since an entry built before may lack what such a lookup switches on; `6` with what `mud`'s own pkg-config answers (flags in the order of the files, versions of `Requires` and `Conflicts` checked), with linker options kept at their libraries in a package made from `.pc` files, and with what target discovery makes of a package (components of one that loads without a target, lists inside generator expressions), which an entry keeps; `7` with a library whose configure went on without content that a `FetchContent_Populate` could not get no longer built, since an entry built before may lack it, and with the folders of the dependencies first for the linker in `commands` recipes and in builds that a library's build starts, too, and with what target discovery makes of a package that is not found without a reason or that replaces `add_library`; `8` with stricter leak checks of what a library installs and links, since an entry built before may name a library of the machine; `9` with `MUD_PROFILE` and both languages for the script of a `mud` library, with definitions that hold a `#`, with what a link among the headers leads to installed in its place, and with C++ named as the language of a static library in a package `mud` writes, since an entry built before lacks each of them; `10` with `mud`'s own pkg-config for every build on Linux, too, since an entry built before may have been built without what it asked for, or with the machine's, and with leak checks of what a package gives in its variables, and a package that links what only another one in its folder loads recorded as broken; `11` with the MSVC runtime library set on every target of a dependency, since a library that chooses one itself (abseil) was built for that one under the key of another, and with the module folders of the packages a library was built against found by its lookups; `12` with trimming that switches a library's shared build and its `-Werror` off, a default target found by its spelling, Linux's `m`, `pthread` and `dl` linked by every `sources` recipe, and the SDK and the headers of `deps` in the environment of `commands`; `13` with no debug information in a dependency unless the project asks for it, and with the MSVC runtime library of the project for a library that asks for a CMake older than 3.15, which was built for the DLL one; `14` with static libraries named `<name>-static.lib` found by a library's lookups on Windows, since an entry built before may lack what one switches on; `15` with the folders of the shared libraries that a recipe's build is built against as the run path of what it links, and with `static_only` in the metadata; `16` with the prefix of an entry left out of its `.pc` files, since what was built against an entry whose home was moved may have taken a header of the machine; `17` with the tools of a recipe told by their content alone, no longer by their folder too, which gave a library built with `mud`'s own CMake or Ninja another key in each user's home; `18` with the dependencies of a `dev` build optimised with the MSVC runtime too, compiled without `NDEBUG` on every system, and built as `Debug` without optimisation with `debug-dependencies`; `19` with the flag of the C++ standard that CMake has for the compiler in recipes, which for C++23 and C++26 is another one than before with `clang-cl` and the newest `cl`, and with what a library takes of the DIA SDK in `machine`; `20` with the plain name of a static target (`libjpeg-turbo::jpeg` of `...::jpeg-static`) defined where a package links it without a lookup, since an entry built before is recorded as broken for it (libtiff built against libjpeg-turbo).

### What the key holds

The settings are the combined ones, whichever layer wrote them: the library's own `mud-package.toml`, the index, `mud.toml` ([index.md](index.md), "The library's own file"). The same settings give the same key wherever they were written. They are those that apply on the system the build runs on, the entry's table for that system laid over its top level ([index.md](index.md), "Settings by system"), so a change to another system's table changes no key here.

| What a build depends on | In the key as | |
|---|---|---|
| The source | `source` | The source identity: commit or archive hash, the submodules fetched with it, a `path` source's fingerprint |
| `subdir` | `settings` | |
| `options` | `options` | **Every** option on the configure command line: the defaults of [interception.md](interception.md), a wrapped `mud` project's own, and the package's, as the text passed. `BUILD_SHARED_LIBS` among them: a shared library and a static one are two entries. An option the settings unset is not there, nor are the three variables that name the chosen Python, unless the settings set them: every library is given those, and `machine` has Python for the ones that use it. Empty for `commands`, which configures nothing with them |
| `find`, `module-only`, `components`, `aliases`, `find-variables` | `settings` | Target discovery, which fills the entry's metadata, reads them; the first three sorted |
| `build` | `settings` | `cmake` when not set |
| `deps` of a CMake build | `settings`, sorted | And each package in `deps` |
| `sources`: `files`, `defines`, `links`, `include`, `headers`, `libraries`, `deps`; its part for this system | `settings.sources` | As written, not expanded: what a glob matches follows from the source. The part for this system is already in the lists, so `platform` is empty |
| `commands`: `tools`, `deps`, `configure`, `build`, `install` | `settings.commands` | As written: what the placeholders stand for follows from the profile, the source and `deps` |
| The `tools` of `commands` | `tools` | Each with the first 16 characters of its file's SHA-256, and not where it was found: `mud`'s own CMake and Ninja are under `<home>`, and `nmake` is in a folder named after the edition of Visual Studio. One whose file cannot be read has its path instead. `mud` runs no program to ask its version |
| `vendor` | `vendor` | Each `FetchContent` name with the source identity of its pin |
| The files `mud` writes: `CMakeLists.txt` of `sources`, the build of a native `mud` project ([generated-cmake.md](generated-cmake.md), "A package built as a dependency") | `generated` | The SHA-256 of each file's text, without the path of the source folder. They name what is linked of each dependency and the version the package says it is, so both are covered |
| Compiler, standard library, C++ standard, build type, debug information, sanitizers, MSVC runtime library, macOS deployment target, SDK and CMake versions | `profile` | The profile key of [toolchain.md](toolchain.md), with the dependency build type, the C++ standard this package is built with (`cpp`), and on Windows the runtime library the project links |
| The packages it sees | `deps` | Its dependency set, required or optional, each by its full build key, which holds its own |
| What it is told about them that their keys do not say | `given` | For every package of the closure: the targets a user of it links (its `targets`, else its default targets), the URLs that mean it, and whether it is handed over as a source |
| What trimming switched | `trimmed` | ([interception.md](interception.md), "Trimming"), as passed. Found by configuring |
| What its configure took from the machine | `machine` | "Libraries of the machine" below. Found by configuring |

What is left out, and why that is safe:

| What | Why |
|---|---|
| `targets` of the package itself | Says how the entry is used, not what is in it. A package built against it has it in `given`; the project reads it at each build |
| The index's version of the package | No build reads it but one that writes it into a file (`sources`), whose text is in `generated`. What needs it takes it from the project's lockfile |
| `trim` | `trimmed` says what it did. On with nothing to switch, it is the same build as off |
| Which project asked, and what its own configure is told (`FetchContent` declarations) | The hook tells a dependency's configure none of it |
| A package's names and URLs in the index that no lookup used | They decide the dependency set. A recorded resolution is used only while every lookup means the same ([interception.md](interception.md), "Recorded resolutions") |
| Environment variables | A build gets a fixed set ([toolchain.md](toolchain.md), "Build environment"): the search paths are `mud`'s own, and `HOME`, `USER`, `LOGNAME`, `TMPDIR`, `TERM`, `LANG`, `LC_*` are the user's, which are the user's in every build of this store. `CC`, `CFLAGS` and the others that `commands` gets come from the profile. The one a dependency's configure searches with, `VULKAN_SDK`, is in `machine` |
| Paths of the compiler, `ar`, `ranlib`, CMake, Ninja, the `tools` of a recipe and of `<home>` | They say where, not what. The compilers' files are hashed in the profile. An `ar` or a Ninja of another version writes the same objects |
| Programs a CMake build ran (`perl`, `bison`), and which version its Python is | See "Known gaps" |

### Libraries of the machine

A dependency may take a library of the platform ([interception.md](interception.md), "Allowlists"): OpenGL, X11, ALSA, the C library's own `libm`, Vulkan's loader. On macOS and Windows these are the SDK's, and the SDK's version is in the profile. On Linux they are files under `/usr` that the distribution's packages replace, and Vulkan is searched with the user's `VULKAN_SDK` everywhere. So, after each configure, `mud` notes:

- on Linux, and for another system than this one ([toolchain.md](toolchain.md), "A toolchain file that names a target"), every library, header and folder of the platform in the configure's cache (what the cache check records as `system_paths`), whatever found it: CMake's Find modules, the library's own, a bare `find_library`. Its identity is the first 16 characters of the SHA-256 of the file a link leads to (a folder is only `folder`);
- on Linux, each package of the allowlist it looked up, found or not, or of which its own files looked for a library in vain ([interception.md](interception.md), "What the platform lacks"), as `package <name>`: a hash of the `.pc` files of that package on the machine, which changes when it is installed, removed or updated;
- `$VULKAN_SDK`, when it looked up Vulkan, found or not: the variable's value, and what is in the folder it names, since an SDK is updated in place, or by moving a link such as `current`. That is told by the content of its header `include/vulkan/vulkan_core.h`, which holds its version, and of its loader (`lib/libvulkan.dylib`, `lib/libvulkan.so`, `lib/vulkan-1.lib`), each as above; one that is not there adds nothing;
- `python`, when its build uses Python, or would if there were one: it looked up `Python3`, `Python`, `PythonInterp` or `PythonLibs`, found or not, a find of its own found the interpreter that `mud` chose ([toolchain.md](toolchain.md), "Build environment"), or its `build.ninja` names it. Its identity is the path of that interpreter, not its content: an update in place is a known gap. A library that uses none is not built again when Python is installed or another one is chosen;
- on Windows, what of Visual Studio's DIA SDK is in the configure's cache, as on Linux: its library by its content. The profile names the compiler and not the version of Visual Studio, of which an update can leave the compiler as it was;
- of a `path` source, each file its build starts from that the folder's fingerprint does not cover ("Path sources" above), by its content.

What is not there has no member in the key: the build is that of a machine that never had it. The names are kept in the recorded resolution, and what each of them is now is worked out **at every use**. So when one is changed or gone, the key is another one, and the library is built again without it or with the new one; when the old one comes back, so does the old entry. A project with nothing else to do compares them too, with what `.mud/state.json` recorded ([generated-cmake.md](generated-cmake.md), "Regeneration"). Like `trimmed`, they are known only once the package is configured, so a package that takes something from the machine is configured once more under its final key before it is built the first time.

A CMake build that a library's build starts by itself (`ExternalProject`) is configured only then. What it takes from the platform goes into the metadata (`nested_machine`), and is checked when the entry is used and by a project that is up to date otherwise: a change is an error, whose help says to delete the entry.

A library that `mud.toml` takes from the machine or has as prebuilt files ([manifest.md](manifest.md), "Libraries that `mud` does not build") is in no key: no library of the store is ever built against one.

### Known gaps

- **Programs a CMake build ran** (`perl`, `awk`, `bison`) are recorded in the metadata (`tools_used`) and are not in the key; of Python only the path is. A configure that runs `${Python3_EXECUTABLE}` by itself, without a lookup and without naming it in the build, is not seen to use it. They make text that is compiled, so a newer one gives another entry nothing it needs; an entry built with a broken one has to be deleted.
- **A library of the machine that a program of the entry links** (`programs_link`) is not in the key: the library's consumers get nothing of it. When it is removed, that program no longer starts until the entry is deleted and built again.
- **What a `commands` recipe's own configure takes from `/usr`** on Linux is not seen ([backends.md](backends.md)), nor is a library a CMake build links by a bare name (`-lm`) that none of its dependencies provides; one that a dependency provides is the store's ([interception.md](interception.md), "Libraries linked by name").
- **The rest of a Vulkan SDK.** An SDK whose header and loader are the same but whose other libraries (`shaderc`, SPIRV-Tools) were replaced alone is taken for the same.
- **A library that appears** on the machine after a configure looked for it is noticed for the packages of the allowlist (`package <name>`), not for another file searched for by a bare `find_library`.
- An entry is trusted only on the machine that built it. Sharing entries between machines (the remote cache, M4) has to close these first.

## Building an entry

For package `D` with key `K`, the key of its current dependency set. Steps 1 to 3 are one pass of the discovery loop ([interception.md](interception.md)); a package with a valid recorded resolution and an existing entry never gets here.

1. Take the entry's lock. Remove whatever an earlier attempt left for this key, but never a complete entry.
2. Fetch the package's `vendor` sources. Write the hook's input, and configure in the empty folder `build/<name>-<key16>/` with the install prefix set to the final path `store/<name>-<key16>/`. For a `sources` recipe and for a native `mud` project, the folder configured is `build/<name>-<key16>.src/`, which holds the files `mud` writes; a `mud` project's configure also gets `-DMUD_PROJECT_DIR=<its source folder>`.
3. If trimming switches an option, the discovery loop adds a dependency, or the configure took something from the machine that the key does not hold yet: release the lock, delete the build folder, and start again with the new key. Otherwise the dependency set is final; if the entry exists, release the lock and use it. When CMake warned that an object file's path is longer than the compiler takes (`CMAKE_OBJECT_PATH_MAX`, 250 characters on Windows, which a library with long folder and target names reaches), configure once more from step 1 with `-DCMAKE_INTERMEDIATE_DIR_STRATEGY=SHORT`, which names object files and their folders by a hash. The key does not change: the names are in no installed file but the member names of a static library.
4. Cache check.
5. Build (`cmake --build`).
6. Header check.
7. Install, with `cmake --install <build folder>` and no `--prefix`, so that every install script sees the final prefix:
   - On Linux and macOS into a staging folder: `DESTDIR=<home>/store/<name>-<key16>.tmp-<pid>`. The files land in `<staging folder>/<absolute final path>`.
   - On Windows straight into the final path, with `DESTDIR` unset. A `commands` recipe installs the same way there ([backends.md](backends.md), "Running").
8. On Linux and macOS, move `<staging folder>/<absolute final path>` to the final path and remove the staging folder. On Windows, read the build folder's `install_manifest.txt`. It is an error when nothing was installed (`` `<name>` installs nothing ``; the library has no install rules, or they are behind an option), or when a file was installed outside the prefix (`` `<name>` installs <file>, outside its prefix <prefix> ``): a file in the staging folder but not under `<absolute final path>`, or on Windows a file the manifest names outside the final path.
9. Installed-files check, shared-library checks, target discovery ([interception.md](interception.md)).
10. In its `.pc` files, write the entry's own prefix as `${pcfiledir}` and the way up from there (`${pcfiledir}/../..`): a home that the user moves goes on working, and no build is told of a folder that is gone, whose headers it would then take from the machine. Write the list of the entry's files, with their sizes, to `.mud-files` in it. Give every file of the entry the time of now: CMake installs files with their time cut to the second, and a program linked in that second with an entry that was deleted since would look newer than the one built again. Then write `.mud-meta.json` into the entry, atomically. **The entry exists from this moment, and only if this file is there.**
11. Release the lock. Delete the build folder, the hook folder and the log.

When any step fails: the entry folder, if step 7 or 8 created it, is removed; the build folder, hook folder and log are kept for inspection; the lock is released. Configure, build and install failures name the log file in their help; check failures (leaks, shared libraries, install and target errors) give their specific fix in `help` instead ([cli.md](cli.md), "Dependency errors").

Why it is done this way:

- **Configured for the final path.** Files that record their own location at configure time, such as most `.pc` files, point at the final path (step 10 then takes it out of the `.pc` files).
- **`DESTDIR`, not `--prefix`.** Files written by install scripts record the prefix the script sees. Catch2 writes its `.pc` files that way; installed with `--prefix <temporary>` they named a folder that no longer existed. `DESTDIR` also keeps an install rule with an absolute destination from writing to the machine.
- **No `DESTDIR` on Windows.** CMake's own install rules drop the prefix's drive before adding `DESTDIR` (`<stage>/Users/...`), but an install script that writes `$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}` itself, as Catch2's and Qt's SBOM do, gets a path with two drives (`C:/stageC:/prefix`) and fails. Installing into the final path needs no staging folder, because the metadata file, not the folder, marks a complete entry (below), and nothing can record a staging path. What Windows loses is the guard against an absolute destination: such a file is written where the rule says, and step 8 finds it in the manifest and fails the build afterwards (files written by an install script are not in the manifest). Linux and macOS keep `DESTDIR`: there the join is a valid path, and absolute destinations (`/etc`, `/usr/lib/udev`) are common in libraries written for them.
- **The metadata file is the marker.** A folder at the final path without it is unfinished or left by a crash; it is never used, and step 1 of the next attempt removes it under the lock. Discovery therefore looks at the entry where its users will find it. (In the spike, discovery in a temporary folder and in the final one gave the same result for all 40 configurations.)
- A staging folder is made and used with the lock held of what it is for (the entry, or the source under `src/`). One whose lock is free is left over from a crash and is deleted when next seen. The process id in its name decides nothing: containers that share a home have ids of their own.

### Using an existing entry

An entry that was damaged since it was built is none: its metadata does not parse, `.mud-files` is gone, or a file of it is gone or has another size ("After an interruption"). The build that needs it removes it, says so in a warning, and builds it again.

An entry is used, rather than built, only when all of these hold; otherwise it is an error whose `help` says to delete the entry folder, or, when it belongs to root, how to take back what `sudo mud` made, or, when it belongs to somebody else, that each user needs a home of their own:

- the entry folder and its `.mud-meta.json` are not symbolic links, and on Linux and macOS both belong to the user running `mud`;
- the metadata names the package and the full key asked for (the folder name holds only 16 characters of it);
- the metadata's `source` is the source identity of the pin being built;
- each file in the metadata's `nested_machine` is what it was.

These checks guard against a mistake, such as a folder copied from another home, an entry made by `sudo mud`, or a link left in the store, not against someone who can write as the user, who could change the files of a valid entry. A stronger check than that of the sizes, a hash of every installed file recorded in the metadata and compared at each use, would read every file of every dependency on each build that resolves dependencies (a second or more for a large library such as Boost or LLVM), and is not done.

Proven on the library corpus of [recipe-size.md](../notes/recipe-size.md) on all three systems; on Windows, the install into the final path by Catch2 and Qt (see [m2-windows.md](../notes/m2-windows.md)).

### Output

CMake's and the build tool's output for a dependency goes to `build/<name>-<key16>.log`. With `-v`, it is also streamed to stderr as it arrives; otherwise it is shown on the terminal only for the step that failed ([cli.md](cli.md)).

### After an interruption

`mud` may be stopped at any moment, the disk may fill up, and files may be lost afterwards: a computer that loses power can leave a file that was just written empty, and cleaning programs delete files they do not know. The next command goes on by itself, without a folder deleted by hand:

| What was left | What the next command does |
|---|---|
| A staging folder in `src/`, `store/` or `tools/`, a build folder, an entry folder without metadata | Deletes it with its lock held, and starts that step again |
| A download that is not whole | It is only ever in a staging folder, or under a temporary name |
| An entry or a source that lacks a file, or has one of another size | Warns, and makes it again. Looked at when dependencies are resolved, and when a project's build failed; not at a build with nothing to resolve, which only looks whether the metadata is there and not empty |
| The hook, a toolchain file, a recorded resolution, the notes in `projects/` | Writes them again when they are not what they should be |
| A copy of the index that is not what was fetched | The next refresh replaces it, also when the index has not moved |
| The folder of a managed tool without its program | Downloads it again |
| `.mud/state.json` that is empty or does not parse | Configures the project again |

An entry or a source of an older `mud` has no list of files and is taken as it is.

## Entry metadata: `.mud-meta.json`

```json
{
  "name": "libpng",
  "version": "1.6.59",
  "key": "<full build key>",
  "source": "git+https://github.com/pnggroup/libpng#<commit>",
  "deps": { "zlib": "<full build key>" },
  "packages": [
    {
      "find": "PNG",
      "mode": "config",
      "config_dir": "lib/cmake/PNG",
      "targets": [
        { "name": "PNG::PNG", "type": "STATIC_LIBRARY" },
        { "name": "PNG::png_static", "type": "STATIC_LIBRARY" }
      ]
    }
  ],
  "broken_configs": [
    {
      "find": "BrokenPkg",
      "error": "target BrokenPkg::lib has the include folder /no/such/dir, which does not exist",
      "targets": [
        { "name": "BrokenPkg::lib", "type": "STATIC_LIBRARY" }
      ]
    }
  ],
  "default_targets": ["PNG::PNG"],
  "optional_not_found": ["BZip2"],
  "vendored": [],
  "tools_used": [{ "entry": "AWK", "path": "/usr/bin/awk" }],
  "system_paths": [],
  "pkgconfig_dirs": ["lib/pkgconfig"],
  "generated": {
    "find": "brotli",
    "from": "pkg-config",
    "files": ["lib/pkgconfig/libbrotlicommon.pc", "lib/pkgconfig/libbrotlidec.pc"]
  }
}
```

- `version` is the index's version, or empty, as the project that built the entry named the package. It is not in the key: one project may take a commit from the index and another name it itself, and both share the entry. So nothing reads it from here to say what version a package is: that is what the project's lockfile says.
- `packages`: one per CMake package name the entry answers to. `mode` is `config` or `module`; `config_dir` is relative to the prefix and empty in Module mode. An alias target has a third field, `alias_of`. A target of a package that defines no target unless asked for components has `component`: the component that brings it ([interception.md](interception.md), "Target discovery").
- `broken_configs`: config packages that failed to load, or packages whose targets are unusable. Each object has `find` and `error`; when the package loaded but had an unusable target, it also holds `targets` (omitted when empty).
- `own_lookups`: present only when not empty. The names that the library's configure looked up and its own Find modules or config files answered, which its installed packages may look up again ([interception.md](interception.md), "What it was built against is found again"): qt's holds `XKB` on Linux.
- `default_targets` is what the default-target rule chose from the exported targets alone. It may be empty.
- `unresolved_requires`: present only when not empty. Each module a `.pc` file of the entry requires that nothing in the build provides, with that file relative to the prefix ([interception.md](interception.md), "Leak checks"): gRPC's holds `{ "file": "lib/pkgconfig/grpc++.pc", "module": "openssl" }`.
- `static_only`: `true` when `mud` cannot build the library as a shared one, whatever its options, and absent otherwise ([interception.md](interception.md), "Shared libraries"): a project that needs it shared is not told to ask for that.
- `platform_lacks`: present only when not empty. The libraries of the platform that the library's own files looked for and this machine lacks ([interception.md](interception.md), "What the platform lacks"): `["xcb-cursor", "xcb-icccm"]` in qt's.
- `programs_link`: present only when not empty. Each library of the machine that a program built with the library links, `entry` the program in the build folder and `path` the library ([interception.md](interception.md), "Leak checks"): fluidsynth's holds `{ "entry": "src/fluidsynth", "path": "/lib/x86_64-linux-gnu/libsndfile.so.1" }`.
- `nested_machine`: present only when not empty. The files of the platform that a build started by the library's build took, each with its identity when it was built ("Libraries of the machine" above).
- `generated`: present only when `mud` wrote the entry's package itself under `lib/cmake/mud-generated/` ([interception.md](interception.md), "Target discovery"). `find` is its CMake package name, `from` is `"pkg-config"`, `"headers"` or `"library"`, and `files` lists the paths relative to the prefix it was made from.
- `source` names the source folder: `src/<name>-<source id>/`, or for a `path` source the folder itself. The hook needs it to answer `FetchContent`, so `mud` fetches a source again when a build needs an entry whose source folder was deleted.
- All paths inside the prefix are relative, with `/`. The entry itself cannot be moved: its own files hold its absolute path.

Exported targets live here and not in the lockfile, because they vary by platform and options while the lockfile must be identical on every machine. The same holds for what a package was built against.

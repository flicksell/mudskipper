# Environment variables

The variables that change what `mud` does. A variable set to an empty string counts as not set, except `NO_COLOR`.

| Variable | Default | Meaning |
|---|---|---|
| `CC`, `CXX` | the system's compiler | The C and the C++ compiler: a path or a name on `PATH` |
| `MUD_HOME` | `~/.mud`; on Windows `%LOCALAPPDATA%\mud` | The per-user folder with the [store](how-it-works.md#the-store). Choose a path without spaces: the build scripts of some libraries cannot handle them. You can [move it](how-it-works.md#move-the-folder) |
| `MUD_CMAKE` | downloaded; [on Alpine and NixOS](platforms.md#linux) the system's | A `cmake` to use, 3.28 or newer, with `ctest` beside it |
| `MUD_NINJA` | the same | A `ninja` to use |
| `MUD_INDEX` | `https://github.com/flicksell/mudskipper-index#main` | Where the library index is fetched from: `<git repository>#<branch>`, with `:<folder>` when `libraries/` is not at its top. `builtin` uses the copy inside `mud` and fetches nothing |
| `MUD_REGISTRY` | | A folder that holds an index, such as a [clone of it](contributing-to-index.md), to use in its place |
| `MUD_NO_PACKAGE_COMMANDS` | | Set to anything: refuse `commands` recipes that a library brings itself, in its `mud-package.toml` or `mud.toml` |
| `MUD_UNPACK_LIMITS` | | `off`: unpack an archive however large it becomes |
| `MUD_NO_AGENTS` | | Set to anything: `mud new` and `mud init` write no `AGENTS.md` |
| `NO_COLOR` | | Set to anything, even empty: no colour |
| `HTTPS_PROXY` | | The proxy that `git` and `curl` go through, which `mud` downloads with: `http://proxy.example.com:8080`. See [Behind a proxy](troubleshooting.md#behind-a-proxy) |

A compiler, CMake, Ninja or registry variable that names something that does not exist is an error.

## Variables your build does not see

An isolated build starts from a clean environment. On macOS and Linux it gets `HOME`, `USER`, `LOGNAME`, `TMPDIR`, `TERM`, `LANG`, `LC_ALL`, `LC_CTYPE` and a `PATH` of `/usr/bin:/bin:/usr/sbin:/sbin`; on Windows, the environment of Visual Studio. `CFLAGS`, `CPATH`, `PKG_CONFIG_PATH`, `CMAKE_PREFIX_PATH` and the like have no effect. This holds for every library, for every project built from `mud.toml`, and for an existing CMake project whose `from-machine` is not `["*"]`.

An existing CMake project can let single variables through with [`[cmake] environment`](manifest.md#cmake). One that is not isolated gets your whole environment.

Programs started by `mud run` and `mud test` always get your environment unchanged.

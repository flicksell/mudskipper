# Environment variables

You can use `mud` without setting any of these.

| Variable | What it does |
|---|---|
| `CC`, `CXX` | The C and the C++ [compiler](compilers.md) to use |
| `MUD_HOME` | The folder where `mud` keeps libraries. Default: `~/.mud`, or `%LOCALAPPDATA%\mud` on Windows. Choose a path without spaces |
| `MUD_CMAKE`, `MUD_NINJA` | Your own `cmake`, 3.28 or newer, or `ninja`. Default: `mud` downloads them. On Alpine and NixOS it uses the system's |
| `HTTPS_PROXY` | The proxy to download through. See [Behind a proxy](troubleshooting-libraries.md#behind-a-proxy) |
| `NO_COLOR` | Set to anything: no colours |
| `MUD_NO_PACKAGE_COMMANDS` | Set to anything: refuse libraries that bring their [own build commands](library-authors.md) |
| `MUD_UNPACK_LIMITS` | `off`: unpack an archive however large it becomes |
| `MUD_NO_AGENTS` | Set to anything: `mud new` writes no `AGENTS.md` |
| `MUD_INDEX` | Use another [list of libraries](contributing-to-index.md#use-an-index-of-your-own): `<git repository>#<branch>`. `builtin` uses the one inside `mud`, without a network |
| `MUD_REGISTRY` | The same, but a folder on your disk |

## Variables that your build doesn't see

`mud` leaves the variables of your shell out of a build, so that it works the same everywhere. `CFLAGS`, `CPATH`, `PKG_CONFIG_PATH` and `CMAKE_PREFIX_PATH` have no effect.

- In a CMake project, let single variables through with [`environment`](manifest.md#cmake). One that isn't [isolated](how-it-works.md#isolation) sees them all.
- Programs that you start with `mud run` and `mud test` see all your variables.

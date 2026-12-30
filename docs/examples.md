# Examples

Small, complete projects from the [`examples/`](../examples/) folder of the repository. A [workflow](../.github/workflows/examples.yml) builds, runs and tests each one on Linux, macOS and Windows, in both profiles.

To try one, run `mud` in its folder:

```mud
$ git clone https://github.com/flicksell/mudskipper
$ cd mudskipper/examples/word-count
$ mud run -- sample.txt
```

Each folder has a `README.md` that says what to look at.

## Programs

| Example | What it is | Libraries |
|---|---|---|
| [word-count](../examples/word-count/) | A command-line tool with options, a table and JSON output | `cli11`, `fmt`, `nlohmann-json` |
| [http-client](../examples/http-client/) | Asks a JSON API over HTTPS | `cpr`, `curl`, `nlohmann-json`, `cpp-httplib` |
| [http-server](../examples/http-server/) | A small JSON API | `cpp-httplib`, `nlohmann-json` |
| [drogon-api](../examples/drogon-api/) | A JSON endpoint in a larger web framework | `drogon` |
| [game-loop](../examples/game-loop/) | A window, a fixed time step and a ball that bounces | `sdl3` |
| [imgui-app](../examples/imgui-app/) | A settings window in an immediate-mode interface | `imgui`, `glfw` |
| [engine-start](../examples/engine-start/) | Every part of a game engine started once, without a screen: window, Vulkan, shaders, assets, physics, sound | `sdl3`, `volk`, `vk-bootstrap`, `shaderc`, `joltphysics`, `ktx`, `imgui` and more |
| [sqlite-notes](../examples/sqlite-notes/) | Notes kept in a database file | `sqlite3` |
| [protobuf-messages](../examples/protobuf-messages/) | Messages whose C++ is generated from a `.proto` file | `protobuf` |

The programs that open a window or wait for requests have an option that does neither: they do one round of their work, print the result and stop.

## Features of `mud`

| Example | What it shows |
|---|---|
| [tested-library](../examples/tested-library/) | A library with `[[test]]` programs and `mud test` |
| [two-tools](../examples/two-tools/) | Two programs and a library in one project |
| [path-dependency](../examples/path-dependency/) | A dependency on a project in the next folder |
| [generated-source](../examples/generated-source/) | `build.cmake` and `[cmake] options`: a source file written during the build |
| [cpp23](../examples/cpp23/) | A newer C++ standard |
| [plain-c](../examples/plain-c/) | A project in C |
| [existing-cmake](../examples/existing-cmake/) | A `CMakeLists.txt` project, from an unchanged build to an isolated one |

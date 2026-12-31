# Examples

Small, complete projects to copy from. They work on Linux, macOS and Windows.

To try one, run `mud` in its folder:

```mud
$ git clone https://github.com/flicksell/mudskipper
$ cd mudskipper/examples/word-count
$ mud run -- sample.txt
```

Each folder has a `README.md` that tells you what to look at.

## Programs

| Example | What it is | Libraries |
|---|---|---|
| [word-count](../examples/word-count/) | A command-line tool with options, a table and JSON output | `cli11`, `fmt`, `nlohmann-json` |
| [http-client](../examples/http-client/) | Asks a JSON API over HTTPS | `cpr`, `curl`, `nlohmann-json`, `cpp-httplib` |
| [http-server](../examples/http-server/) | A small JSON API | `cpp-httplib`, `nlohmann-json` |
| [drogon-api](../examples/drogon-api/) | A JSON API in a larger web framework | `drogon` |
| [game-loop](../examples/game-loop/) | A window with a ball that bounces | `sdl3` |
| [imgui-app](../examples/imgui-app/) | A window with buttons and sliders | `imgui`, `glfw` |
| [engine-start](../examples/engine-start/) | The parts of a game engine: window, Vulkan, shaders, models, physics, sound | `sdl3`, `volk`, `vk-bootstrap`, `shaderc`, `joltphysics`, `ktx`, `imgui` and more |
| [sqlite-notes](../examples/sqlite-notes/) | Notes kept in a database file | `sqlite3` |
| [protobuf-messages](../examples/protobuf-messages/) | Messages whose C++ is generated from a `.proto` file | `protobuf` |

## Features of `mud`

| Example | What it shows |
|---|---|
| [tested-library](../examples/tested-library/) | A library with tests |
| [two-tools](../examples/two-tools/) | Two programs that share a library |
| [path-dependency](../examples/path-dependency/) | A library in the next folder |
| [generated-source](../examples/generated-source/) | A source file that is written during the build |
| [cpp23](../examples/cpp23/) | C++23 |
| [plain-c](../examples/plain-c/) | A project in C |
| [existing-cmake](../examples/existing-cmake/) | A CMake project, first unchanged, then isolated |

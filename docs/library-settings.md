# Change how a library is built

Most libraries work as they come. When you need a feature turned on or off, a patched copy or a debug build, change the library's entry in `mud.toml`.

## Turn a feature on or off

Write the library as a table, and set its own CMake options:

```toml
[dependencies.spdlog]
version = "1"
options = { SPDLOG_NO_EXCEPTIONS = true }
```

The next build compiles the library again with the new setting. The library's page in the [index](../index/libraries/) lists its common options, and its own documentation has the rest.

Some libraries use another library only if it is there, for example to read one more file format. Add that library to your project, and they will find it.

`mud` doesn't build a library's tests, examples and tools. To keep them, set `trim = false`.

`cpp = 17` compiles one library as another C++ version, and `targets` picks the parts to link. The [`mud.toml` reference](manifest.md#settings) has all the settings.

## Use your own copy

If you fixed something in a fork, keep the library's name and give your repository:

```toml
[dependencies]
zlib = { git = "https://github.com/me/zlib", branch = "fix" }
```

Every library in your project that needs zlib now uses yours.

## Change a library that another one brings

When you don't use a library yourself, write its entry under `[overrides]`. You can set the version, the source or the options:

```toml
[overrides]
fmt = "11.2.0"
```

This version is used whatever the other libraries ask for.

## Only in dev builds

A profiler or a debug overlay helps while you work, but shouldn't be in the program you ship:

```mud
$ mud add tracy --profile dev
    Updating index from https://github.com/flicksell/mudskipper-index (main)
      Adding tracy 0.15.1 to dependencies, in the dev profile only
```

This writes:

```toml
[dependencies]
tracy = { version = "0.15.1", profiles = ["dev"] }
```

Tracy records nothing until you turn it on. So give it that option, too:

```toml
[dependencies]
tracy = { version = "0.15.1", profiles = ["dev"], options = { TRACY_ENABLE = true } }
```

`mud build --release` leaves the library out:

```
    Skipping `tracy`, which mud.toml has in the dev profile only
```

Your code has to compile without it. Ask whether the header is there:

```cpp
#include <cstdio>

#if __has_include(<tracy/Tracy.hpp>)
#include <tracy/Tracy.hpp>
#else
#define ZoneScoped
#endif

int main() {
  ZoneScoped;
  std::puts("a frame");
}
```

If you forget, the release build stops and tells you:

```
/home/me/game/src/main.cpp:2:10: fatal error: 'tracy/Tracy.hpp' file not found
error: building `game` failed
  help: `tracy/Tracy.hpp` belongs to `tracy`, which mud.toml has in the dev profile only: put the code that needs it inside `#if __has_include(<tracy/Tracy.hpp>)`, or remove `profiles` from its entry
```

In [`build.cmake`](build-cmake.md), ask for the library's target:

```cmake
if(TARGET Tracy::TracyClient)
  target_compile_definitions(bin_game PRIVATE GAME_PROFILER)
endif()
```

Your tests are part of a release build, too, so the same goes for them.

If another library needs it too, it is in your release build all the same.

You can also have a library [on one system only](cross-platform.md#a-library-on-one-system-only).

## Debug a library

Libraries are optimised, also in dev builds, and your debugger steps over their code. To step into it:

```toml
[build]
debug-dependencies = true
```

All your libraries are then compiled once more, for debugging. They run slower and take more disk space, so turn it off when you are done.

## Shared libraries

[Use a shared library](dependencies.md#use-a-shared-library) shows how to ask for one. Your program starts as before, on your machine.

To give the program to someone else, use [`mud install`](ship.md). It copies the library along.

Not every library can be a shared one. `mud` stops and tells you when it can't. On Windows, some build a DLL that exports nothing: add `CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS = true` to the `options`.

If a shared library and your program both use a third library, make that one shared too. Otherwise your program has two copies of it.

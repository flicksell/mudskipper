# generated-source

A program whose table of planets is a C++ file written during the build from `data/planets.csv`. `mud.toml` has no key for that, so `build.cmake` says it in CMake.

```mud
$ mud run
...
[1/4] Generating planets.cpp from planets.csv
...
Jupiter is large
Saturn is large
Uranus is large
8 planets, 288 moons
```

Add a line to `data/planets.csv` and run it again: the file is generated anew, and only what depends on it is compiled.

Look at:

- `build.cmake`: `mud` includes it at the end of the CMake project it generates, where the program is the target `bin_generated-source`. [The build.cmake escape hatch](../../docs/getting-started.md#the-buildcmake-escape-hatch) lists the names it can use.
- `[cmake] options` in `mud.toml`: `LARGE_PLANET_KM` is a CMake cache variable, and `build.cmake` turns it into a definition.
- `cmake/planets.cmake` is the generator. CMake runs it, so the build needs no Python or shell.

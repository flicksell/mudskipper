# path-dependency

Two projects side by side: `drawing`, a program, uses `shapes`, a library in the folder next to it, which uses `fmt` from the index.

```mud
$ cd drawing
$ mud run
...
circle of radius 1.5: area 7.07
rectangle 3 x 4.5: area 13.50
$ mud tree
drawing v0.1.0
  shapes
    fmt 12.2.1
```

Look at:

- `drawing/mud.toml`: `shapes = { path = "../shapes" }`, written by `mud add shapes --path ../shapes`.
- `drawing` does not name `fmt`. It comes with `shapes`, whose own `mud.toml` asks for it.
- Change a format in `shapes/src/shapes.cpp` and run `mud run` in `drawing` again: `mud` sees the change and builds `shapes` first.

# two-tools

Two programs, `encode` and `decode`, that share a Base64 library in the same project. No dependencies.

```mud
$ mud run --bin encode -- "hello mud"
...
aGVsbG8gbXVk
$ mud -q run --bin decode -- aGVsbG8gbXVk
hello mud
```

With several programs, `mud run` asks which one:

```mud
$ mud run
error: package `two-tools` has several executables
  help: choose one with `--bin <name>`: decode, encode
```

Look at:

- The two `[[bin]]` tables in `mud.toml`. The library needs none: `src/` and `include/` are one by convention, and both programs link it.
- `mud build` builds all three. The programs are in `.mud/build/dev/bin/`.

# plain-c

A project in C, with no C++ in it: it compresses a file in memory with `zlib` and checks that it comes back.

```mud
$ mud run -- src/main.c
...
zlib 1.4: 1724 bytes became 746, and came back the same
```

Look at:

- `c = 17` in `mud.toml`, and `src/main.c`: the extension says which compiler builds it.
- `zlib` comes from the index, not from the system, on every machine.

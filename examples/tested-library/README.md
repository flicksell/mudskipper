# tested-library

A library of Roman numerals with two test programs that use `catch2`.

```mud
$ mud test
...
    Start 1: convert
1/2 Test #1: convert ..........................   Passed    0.27 sec
    Start 2: refuse
2/2 Test #2: refuse ...........................   Passed    0.27 sec

100% tests passed out of 2

Total Test time (real) =   0.55 sec
```

`mud test refuse` runs one of them.

Look at:

- `[dev-dependencies]` in `mud.toml`: only the tests link `catch2`. A project that depends on this library never builds it.
- `[lib]` and `[[test]]` spell out what `mud` would also find by itself: `src/` and `include/` are the library, and each file in `tests/` is a test. Delete the three tables and `mud test` runs the same tests.
- `[build]` turns every warning on and makes it an error, for this project's own code only.

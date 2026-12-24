# word-count

A command-line tool with three libraries from the index: `cli11` for the options, `fmt` for the table and `nlohmann-json` for `--json`.

```mud
$ mud run -- sample.txt
...
the             9  *********
fish            3  ***
in              3  ***
a               2  **
and             2  **
$ mud -q run -- --json -n 1 sample.txt
[
  {
    "word": "the",
    "count": 9
  }
]
```

Look at:

- `mud.toml`: three lines under `[dependencies]`, each written by `mud add <name>`. No include paths or link lines.
- Everything after `--` goes to the program: `mud run -- --help` prints its own help.
- `mud run --release -- sample.txt` builds the program and its libraries optimised, beside the `dev` build.

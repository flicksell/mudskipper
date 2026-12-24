# sqlite-notes

Notes in a SQLite database file, with the C library `sqlite3` behind a small C++ class.

```mud
$ mud run -- add "Buy milk"
...
note 1
$ mud -q run -- add "Read about mudskippers"
note 2
$ mud -q run -- find mud
2  Read about mudskippers
```

`mud run -- --check` does the same in memory and leaves no file. The notes are in `notes.db`, in the folder you run it from.

Look at:

- `mud info sqlite3`: SQLite is one C file without a build system, and its index entry says how `mud` compiles it.
- `statement` in `src/main.cpp`: a `unique_ptr` with SQLite's own function as its deleter, and values given with `?1` instead of being pasted into the SQL.

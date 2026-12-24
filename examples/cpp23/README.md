# cpp23

A calculator in C++23. `cpp = 23` in `mud.toml` is all that selects the standard.

```mud
$ mud run -- "2 * (3 + 4) / 4"
...
2 * (3 + 4) / 4 = 3.5
$ mud -q run -- "2 * (3 + "
2 * (3 + 
         ^ expected a number
```

Look at `std::expected` in `src/main.cpp`: a number or an error, passed on with `and_then` and `transform` instead of exceptions.

`mud doctor` says which compiler `mud` uses. This program needs GCC 13, Apple Clang 16 or Visual Studio 2022, or newer.

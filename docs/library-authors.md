# Make your library easy to add

You wrote a library, and want people to use it with one command:

```sh
mud add yourlib --git https://example.com/yourlib.git
```

If your library has a `mud.toml`, or a CMake build with install rules, this works already. If people need settings to build it, put them into your repository, in a file called `mud-package.toml` beside your `CMakeLists.txt`:

```toml
options = { YOURLIB_INSTALL = true }
targets = ["yourlib::core"]
```

If it has no CMake build, name the source files:

```toml
build = "sources"

[sources]
files = ["cdict.c"]
```

You can use the settings of a [library in `mud.toml`](manifest.md#settings), without the ones that say where the source is. Someone who uses your library can still change them in their own `mud.toml`.

To try it, make a small project and add your library from its folder: `mud add yourlib --path ../yourlib`.

If your file runs commands of its own (`build = "commands"`), `mud` tells people so, and they can [refuse](environment.md).

## For people who don't use `mud`

If your library has a `mud.toml`, others can use it from their own CMake project too. You don't need a `CMakeLists.txt` for that: `mud install --prefix dist` makes a CMake package that their `find_package` understands, and a file for pkg-config. [Give your library to others](ship.md#a-library) shows what they write.

## Put it on the list

To let people type `mud add yourlib` and nothing more, [add it to the index](contributing-to-index.md).

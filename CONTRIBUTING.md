# Contributing

## Adding a library to the index

The index is the `registry/` folder of this repository: one TOML file per library. `mud`
fetches it from here, so a library you add can be used as soon as your pull request is merged,
without a new release of `mud`.

### 1. Write the entry

Create `registry/<name>.toml`. The name is lower case and is what people type in
`mud add <name>`. For example, `registry/cjson.toml`:

```toml
name = "cjson"
version = "1.7.19"

git = "https://github.com/DaveGamble/cJSON"
tag = "v1.7.19"
rev = "c859b25da02955fef659d658b8f324b5cde87be3"

find = ["cJSON"]

[options]
BUILD_SHARED_AND_STATIC_LIBS = false
ENABLE_CJSON_TEST = false
ENABLE_CJSON_UNINSTALL = false
```

- Pin a release: `tag` and the full 40-character `rev` it points at
  (`git ls-remote https://github.com/<owner>/<repo> refs/tags/<tag>^{}`), or `url` and
  `sha256` of a release archive.
- Add settings only when the library needs them: `options` to switch off tests, examples and
  shared builds, `targets` when it exports several libraries, `find` for the names other
  projects use in `find_package`. Every key is described in
  [docs/contracts/index.md](docs/contracts/index.md).

### 2. Add a consumer

A consumer is a tiny program that uses the library and exits 0. Add one either as
`tests/corpus/consumers/<name>.cpp` (or `.c`), or as a table in
`tests/corpus/consumers.toml`:

```toml
[consumers.cjson]
target = "cjson"
includes = ["<cjson/cJSON.h>"]
use = 'return cJSON_Version()[0] != 0 ? 0 : 1;'
```

An entry without a consumer is not accepted.

### 3. Try it

Build `mud` (see [README.md](README.md)), then point `MUD_REGISTRY` at the folder, which makes
it the whole index:

```sh
MUD_REGISTRY=$PWD/registry python3 tests/corpus/run.py --mud build/mud --only cjson
```

This makes a project that depends on the library, builds it, and runs the consumer. Or by hand,
in any project: `MUD_REGISTRY=/path/to/registry mud add cjson && mud run`.

### 4. Open a pull request

The **Index entry check** workflow runs on it. For each entry the pull request adds or
changes, it:

- refuses it when it has no consumer;
- checks the pin: the tag points at `rev` (or the commit exists), or the archive has `sha256`;
- builds it with its consumer, and runs that, on Linux, macOS and Windows;
- writes a table of the results into the run's summary.

A library that cannot build on one of them can still be accepted; say why in the pull request.

## Using another index

`MUD_INDEX` says where `mud` fetches the index from: a git repository, then optionally
`#<branch>:<folder>`. The default is `https://github.com/flicksell/mudskipper#main:registry`. A
company can keep its own index in a repository of its own and set `MUD_INDEX` to it.
`MUD_INDEX=builtin` uses only the copy inside `mud` and never fetches.

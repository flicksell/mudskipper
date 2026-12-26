# Contributing

## Adding a library to the index

The index is a repository of its own, [flicksell/mudskipper-index](https://github.com/flicksell/mudskipper-index), with one TOML file per
library. Open the pull request there; its
[CONTRIBUTING.md](https://github.com/flicksell/mudskipper-index/blob/main/CONTRIBUTING.md) has an example from
nothing to a merged entry. `registry/` here is a copy of it, compiled into `mud`: never change an
entry in it, but take a newer copy with `python3 tools/refresh-index.py`. `mud` fetches the index
from its repository, so a library you add can be used as soon as your pull request is merged,
without a new release of `mud`. The full guide, with every key, is
[docs/contributing-to-index.md](docs/contributing-to-index.md). In short:

1. **Write the entry**, `registry/<name>.toml`. The name is lower case and is what people type
   in `mud add <name>`. Pin a release: `tag` and the full 40-character `rev` it points at
   (`git ls-remote https://github.com/<owner>/<repo> refs/tags/<tag>`), or `url` and `sha256`
   of a release archive. Add settings only when the library needs them: `options` to switch off
   tests, examples and shared builds, `targets` when it exports several libraries, `find` for
   the names other projects use in `find_package`.

2. **Add a consumer**: a tiny program that uses the library and exits 0, as
   `tests/corpus/consumers/<name>.cpp` (or `.c`), or as a table in
   `tests/corpus/consumers.toml`:

   ```toml
   [consumers.cjson]
   target = "cjson"
   includes = ["<cjson/cJSON.h>"]
   use = 'return cJSON_Version()[0] != 0 ? 0 : 1;'
   ```

   An entry without a consumer is not accepted.

3. **Try it.** Build `mud` (see [README.md](README.md)), then point `MUD_REGISTRY` at the
   folder, which makes it the whole index:

   ```sh
   MUD_REGISTRY=$PWD/registry python3 tests/corpus/run.py --mud build/mud --only <name>
   ```

   This makes a project that depends on the library, builds it, and runs the consumer. Or by
   hand, in any project: `MUD_REGISTRY=/path/to/registry mud add <name> && mud run`.

4. **Open a pull request.** The **Index entry check** workflow runs on it. For each entry the
   pull request adds or changes, it refuses one without a consumer; checks the pin (the tag
   points at `rev`, or the commit exists, or the archive has `sha256`); builds it with its
   consumer, and runs that, on Linux, macOS and Windows; and writes a table of the results into
   the run's summary. A library that cannot build on one of them can still be accepted: say why
   in the pull request.

## Using another index

`MUD_INDEX` says where `mud` fetches the index from: a git repository, then optionally
`#<branch>:<folder>`. The default is `https://github.com/flicksell/mudskipper-index#main:registry`. A
company can keep its own index in a repository of its own and set `MUD_INDEX` to it.
`MUD_INDEX=builtin` uses only the copy inside `mud` and never fetches.

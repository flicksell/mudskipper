# Contributing

## Adding a library to the index

The index is a repository of its own, [flicksell/mudskipper-index](https://github.com/flicksell/mudskipper-index):
open the pull request there. Its
[CONTRIBUTING.md](https://github.com/flicksell/mudskipper-index/blob/main/CONTRIBUTING.md) goes
from nothing to a merged entry with an example. `mud` fetches the index from there, so a library
can be used as soon as its pull request is merged, without a new release of `mud`.

`registry/` in this repository is a copy of the index at the commit in `INDEX_REF`, compiled into
`mud`. Never change an entry in it; `python3 tools/refresh-index.py` takes the newest index, and CI
checks that the copy is equal to that commit.

## Using another index

`MUD_INDEX` says where `mud` fetches the index from: a git repository, then optionally
`#<branch>:<folder>`. The default is `https://github.com/flicksell/mudskipper-index#main:registry`. A
company can keep its own index in a repository of its own and set `MUD_INDEX` to it.
`MUD_INDEX=builtin` uses only the copy inside `mud` and never fetches.

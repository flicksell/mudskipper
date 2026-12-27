# Contributing

| You want to | Go to |
|---|---|
| Report a bug, or a CMake project that `mud` does not build | [New issue](https://github.com/flicksell/mudskipper/issues/new/choose) |
| Report a vulnerability | [SECURITY.md](SECURITY.md) |
| Add or change a library of the index | [flicksell/mudskipper-index](https://github.com/flicksell/mudskipper-index) and its [CONTRIBUTING.md](https://github.com/flicksell/mudskipper-index/blob/main/CONTRIBUTING.md) |
| Change `mud` or its documentation | [For contributors](docs/for-contributors.md): the specification, the tests and the notes |

For a change that is more than a fix, open an issue first. A pull request needs a test that fails without it.

What you contribute is under the licence of the project, [MIT](LICENSE).

## The copy of the index in this repository

`mud` fetches the index from its own repository, so a library can be used as soon as its pull request is merged there, without a new release of `mud`. `index/` here is a copy of it at the commit in `INDEX_REF`, compiled into `mud`. Never change a library in it: `python3 tools/refresh-index.py` takes the newest index, and CI checks that the copy is equal to that commit.

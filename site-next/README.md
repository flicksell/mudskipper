# mudbuild.github.io

The site of [mudskipper](https://github.com/flicksell/mudskipper) (`mud`), a build and package tool for C and C++: a landing page, the user documents, and a page for every library of the mud index. Static files, made with Astro and Starlight; nothing on the pages is loaded from elsewhere.

This repository holds the site. What it says comes from two others, read while it is built:

- [mudskipper](https://github.com/flicksell/mudskipper): the documents, and the scripts that read an entry and its measurements;
- [mudskipper-index](https://github.com/flicksell/mudskipper-index), the mud index: in `libraries/` each library with its versions, notes and example program, in `measured/` what its builds measured, and in `tools/library.py` the code that reads them.

Nothing on a library's page is written here. To change one, change its files there; "Improve this page" leads to its `notes.md`, or to its `library.toml` when it has none.

## Build

Needs Node 22.23 or newer, Python 3.11 or newer, and a checkout of each. That of the index needs its history: the versions a library had, and the day each was added, come from `git log`.

```sh
git clone https://github.com/flicksell/mudskipper ../mudskipper
git clone https://github.com/flicksell/mudskipper-index mud-index
export MUDSKIPPER=../mudskipper
npm ci
npm run build                 # into dist/
npm run check                 # links, libraries, notes, mud commands, contrast, search
npm run check:reproducible    # two builds, same bytes
```

`site.json` holds the settings. An environment variable replaces one for a single build:

| Setting | Variable | What it is |
|---|---|---|
| `origin`, `base` | `SITE_BASE` | Its address, and the path it is served under |
| `url` | | The repository of the site |
| `tool` | `MUDSKIPPER` | The checkout of `mudskipper`, from this folder, and its address |
| `index` | `INDEX` | The same for the mud index |

`SOURCE_DATE_EPOCH` is the time of the build in seconds. Without it, the time of the newest commit is used, so that the same sources always give the same files.

## Preview

Open `dist/index.html`: the pages and the library search work from the disk. The search through the documents needs a server:

```sh
python3 -m http.server --directory dist 8000
```

## Deploy

[deploy.yml](.github/workflows/deploy.yml) builds, checks and deploys:

- on a push to `main`, and by hand;
- when another repository sends `sources-changed`, which needs a token that may write to this one:

  ```sh
  gh api repos/mudbuild/mudbuild.github.io/dispatches -f event_type=sources-changed
  ```

- once an hour, if something changed. The site serves the commits it was built from as `/build.json`; when the three repositories still have those, the workflow ends there.

The foot of every page says the same commits and the time. The repository's Pages settings must name GitHub Actions as the source.

## Notes on a library

They are the `notes.md` files of the mud index, whose [CONTRIBUTING.md](https://github.com/flicksell/mudskipper-index/blob/main/CONTRIBUTING.md) says what they hold. [data/notes.py](data/notes.py) reads them, and a mistake in one stops the build and names it. The site writes the lines for `mud.toml` from the table of `## If you need more`, and works out from the measurements whether a combination has been built.

## Where the rest of a page comes from

| What | From |
|---|---|
| Recipe, options and their reasons, names, example program | The mud index, through `site/libraries.py` of `mudskipper` |
| Results, times, disk, what a build found or did without, compilers | The measurements of the mud index |
| The numbers of the landing page | `data/build_data.py`, from the entries, and their measurements. The checks refuse a number typed into the page |
| The projects built with `mud` | `data/projects.json`: `data/fetch_projects.py` writes it, from the workflow runs it lists |
| The sizes of the recipes | `data/recipe-sizes.json`: `data/compare_recipes.py` writes it, from clones of vcpkg and of Conan Center. Without them it counts the recipes of the mud index again |
| Website and topics | `data/upstream.json`, from GitHub: `python3 data/fetch_upstream.py` writes it |

[data/build_data.py](data/build_data.py) puts them together in `.data/libraries/<name>.json`. The page is made from that file, and it is served as `/lib/<name>.json`.

## Drawings

Everything drawn is SVG written by hand, in the colours of the theme: the diagrams in [src/drawings](src/drawings), the mark in [brand/c-letter.svg](brand/c-letter.svg). `brand/` also has the other candidates for the mark; [marks.png](brand/marks.png) shows them all, from `marks.html`, which `python3 brand/sheet.py` writes. `public/social.png` is a picture of `brand/social.html`.

## Words

The pages speak to a C++ developer who has never heard of this project. They say what a thing does for that reader: "CI builds and runs this example", not where our records have it. The checks refuse a few words of our own testing.

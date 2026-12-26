# mudbuild.github.io

The site of [mudskipper](https://github.com/flicksell/mudskipper) (`mud`), a build and package tool for C and C++: a landing page, the user documents, and a page for every library of the mud index. Static files, made with Astro and Starlight; nothing on the pages is loaded from elsewhere.

This repository holds the site and the notes on the libraries. The documents, the recipes and the measurements are read from other repositories while the site is built: nothing on a library's page is written by hand but its note.

## Build

Needs Node 22.23 or newer, Python 3.11 or newer, and a checkout of `flicksell/mudskipper` with its history: the day a version was added comes from `git log`.

```sh
git clone https://github.com/flicksell/mudskipper ../mudskipper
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
| `tool` | `MUDSKIPPER` | The checkout of `mudskipper`, from this folder, and its address: the documents, and the code that reads the rest |
| `index` | `INDEX` | The checkout of the mud index and its address, and where in it the recipes (`registry`), the example programs (`consumers`) and the measurements (`status`) lie, and `runs`, the workflow runs that measured |
| `notes` | | Where the notes lie, and where "Improve this page" leads |

`SOURCE_DATE_EPOCH` is the time of the build in seconds. Without it, the time of the newest commit is used, so that the same sources always give the same files.

### When the index has a repository of its own

Today the mud index is part of `mudskipper`, and both settings name the same checkout. Once `flicksell/mudskipper-index` holds it:

1. Move `registry/` with its history. The versions a library had, and the day each was added, come from it, and a note on an older version stops the build when the history does not have that version.
2. In `site.json`, set `index.url`, `index.path`, and the three paths in it. `consumers` is the folder that has `consumers.toml` and `consumers/`. For notes kept there, set `notes.path` to `{index}/notes`, and `notes.url`.
3. In [deploy.yml](.github/workflows/deploy.yml), change `repository` in "Check out the mud index".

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

`notes/<name>.md` says what nothing can measure. Every library has one, most of them these few lines:

```markdown
---
description: Data format read in place, with a schema compiler (FlatBuffers)
licence: Apache-2.0
categories: Serialization
---
```

The checks require these three:

- `description`: what the library is, in one line of at most 95 characters. No praise and no list of who uses it. In double quotes when it holds a colon.
- `licence`: the SPDX expression of the version in the index, from its source.
- `categories`: up to three of the list in [data/notes.py](data/notes.py), the best fitting first.

More lines, where they apply:

- `homepage`, `documentation`: addresses
- `apt`, `dnf`, `pacman`, `brew`, `winget`, `pip`: what to install on the machine first
- `withdrawn`: a version not to use, and why

Then any of these sections, in Markdown: `## Use it`, `## What you get`, `## If you need more`, `## Platforms`, `## Warnings`. [drogon.md](notes/drogon.md) has most of them.

`## If you need more` begins with a table:

| Column | What it holds |
|---|---|
| For | The use case |
| Add | Libraries of the mud index, by name |
| Set | Settings in backticks. `KEY = value` is an option of the library, `windows.KEY = value` one for a system, `other.KEY = value` one of another library, and `targets = [...]` or `deps = [...]` a setting that is no option |
| Built | Optional: a link to an example that is built |
| Note | Optional |

The site writes the lines for `mud.toml` from it, and works out from the measurements whether the combination has been built.

Links are written as from `registry/` in `mudskipper`: `zlib.toml` for a library, `../docs/platforms.md` for a document. A mistake in a notes file stops the build and names it.

## Where the rest of a page comes from

| What | From |
|---|---|
| Recipe, options and their reasons, names, example program | The mud index, through `site/libraries.py` of `mudskipper` |
| Results, times, disk, what a build found or did without, compilers | The measurements of the mud index |
| The numbers of the landing page | `data/build_data.py`, from the entries, and their measurements. The checks refuse a number typed into the page |
| The projects built with `mud` | `data/projects.json`: `data/fetch_projects.py` writes it, from the workflow runs it lists |
| The sizes of the recipes | `data/recipe-sizes.json`: `data/compare_recipes.py` writes it, from clones of vcpkg and of Conan Center |
| Website and topics | `data/upstream.json`, from GitHub: `python3 data/fetch_upstream.py` writes it |

[data/build_data.py](data/build_data.py) puts them together in `.data/libraries/<name>.json`. The page is made from that file, and it is served as `/lib/<name>.json`.

## Drawings

Everything drawn is SVG written by hand, in the colours of the theme: the diagrams in [src/drawings](src/drawings), the mark in [brand/c-letter.svg](brand/c-letter.svg). `brand/` also has the other candidates for the mark; [marks.png](brand/marks.png) shows them all, from `marks.html`, which `python3 brand/sheet.py` writes. `public/social.png` is a picture of `brand/social.html`.

## Words

The pages speak to a C++ developer who has never heard of this project. They say what a thing does for that reader: "CI builds and runs this example", not where our records have it. The checks refuse a few words of our own testing.

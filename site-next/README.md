# mudbuild.github.io

The site of [mudskipper](https://github.com/flicksell/mudskipper) (`mud`), a build and package tool for C and C++: a landing page, the user documents, and a page for every library of the mud index. Static files, made with Astro and Starlight; nothing on the pages is loaded from elsewhere.

This repository holds the site and the notes on the libraries. The documents, the recipes and the measurements are read from a checkout of `flicksell/mudskipper` while the site is built.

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
| `mudskipper` | `MUDSKIPPER` | Path of the checkout, from this folder |
| `base` | `SITE_BASE` | Path the site is served under |
| `origin` | | Its address |
| `notes` | | Where "Improve this page" leads |

## Preview

Open `dist/index.html`: the pages and the library search work from the disk. The search through the documents needs a server:

```sh
python3 -m http.server --directory dist 8000
```

## Deploy

[deploy.yml](.github/workflows/deploy.yml) builds, checks and deploys on a push to `main`, by hand, and once a day, which is when changes to the documents, the recipes and the measurements arrive. The repository's Pages settings must name GitHub Actions as the source.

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
| Recipe, options and their reasons, names, example program | `registry/` and `tests/corpus/`, through `site/libraries.py` |
| Results, times, disk, what a build found or did without, compilers | `site/status.json` |
| The numbers of the landing page | `data/build_data.py`, from the entries, `site/status.json` and `docs/notes/held-out-2.md`. The checks refuse a number typed into the page |
| Website and topics | `data/upstream.json`, from GitHub: `python3 data/fetch_upstream.py` writes it |

[data/build_data.py](data/build_data.py) puts them together in `.data/libraries/<name>.json`. The page is made from that file, and it is served as `/lib/<name>.json`.

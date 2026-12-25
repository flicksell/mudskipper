# The site

The landing page, the user documents of `docs/`, and a page for each library of the mud index, as static files. Made with Astro and Starlight; nothing on the pages is loaded from elsewhere.

```sh
npm ci
npm run build                 # into dist/
npm run check                 # links, libraries, mud commands, contrast, search
npm run check:reproducible    # two builds, same bytes
```

Needs Node 22.23 or newer, Python 3.11 or newer, and a checkout with its history: the day a version was added comes from `git log`. Pages open from the disk as well (`dist/index.html`), but for the documentation search, which needs a server.

The address is in `site.json`; `SITE_BASE=/mudskipper/ npm run build` builds for a path. Every link inside the site is relative to its page.

## Where a library's page comes from

| What | From |
|---|---|
| Recipe, options and their reasons, names, example program, results by system | `site/libraries.py`, which reads `registry/`, `tests/corpus/` and `site/status.json` |
| Build time, disk, optional packages it did without, programs and libraries of the machine | `data/measured.json`, from the same corpus runs: `python3 data/fetch_measured.py` |
| Description, licence, website and topics, where the notes have none | `data/upstream.json`, from GitHub: `python3 data/fetch_upstream.py` |
| Everything nothing can measure | `notes/<name>.md`, below |

`data/build_data.py` puts them together in `.data/libraries/<name>.json`, which the page is made from and which is served as `/lib/<name>.json`.

## Notes

Optional, one Markdown file per library, meant to lie beside its recipe. Every part of it is optional too. A block of `key: value` lines, then up to four sections:

- `description`, `licence` (an SPDX expression), `categories`, `homepage`, `documentation`
- `apt`, `dnf`, `pacman`, `brew`, `winget`, `pip`: what to install on the machine first
- `withdrawn`: a version not to use, and why
- `## What you get`, `## Platforms`, `## Warnings`: Markdown
- `## If you need more`: a table

In the table, **Add** names libraries of the mud index. **Set** holds settings in backticks: `KEY = value` is an option of the library, `windows.KEY = value` one for a system, `other.KEY = value` one of another library, and `targets = [...]` a setting that is not an option. The site writes the `mud.toml` lines from them. Whether the combination has been built is computed from the measurements; a row can only point at an example that is built, in a **Built** column. Links go to `<name>.toml` for a library and to files of the repository by path.

A mistake in a notes file stops the build and names the line.

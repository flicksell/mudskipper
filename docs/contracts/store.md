# Store: the per-user folder

Status: the `tools/` part is frozen for M0. The rest is a draft, frozen at the start of M1.

## Location

`~/.mud` on macOS and Linux, `%LOCALAPPDATA%\mud` on Windows, or `MUD_HOME` when set.

## Layout

```
<home>/
  tools/<tool>-<version>/     managed CMake and Ninja (M0)
  src/<name>-<source id>/     unpacked dependency sources. Never modified after unpacking
  build/<name>-<key>/         scratch build folders. Safe to delete at any time
  store/<name>-<key>/         install prefixes, one per built dependency
  locks/<key>.lock            one lock file per store entry
  registry/                   local clone of the recipe registry (M3)
```

- `<source id>` and `<key>` are the first 16 hexadecimal characters of a SHA-256. Folder names stay short because Windows limits paths to 260 characters.
- The version is not part of a folder name. It is recorded in the entry's metadata.

## Sources

| Source in the manifest | Pinned in the lockfile by | Fetched with |
|---|---|---|
| `git` on GitHub or GitLab | Full commit SHA | The host's archive for that commit, via `curl` and `tar` |
| `git` anywhere else, or a repository with submodules | Full commit SHA | `git`, with end-of-line conversion off |
| `url` | SHA-256 of the archive, given in the manifest | `curl` and `tar` |
| `path` | Not pinned | Used in place, never copied |

- A `tag` or `branch` is resolved to a commit once, when the lockfile entry is created, and again only on `mud update`.
- On Windows, where `git` is not part of the system, `mud` downloads MinGit into `tools/` the first time `git` is needed.
- **Known gap:** an archive fetched by commit is trusted to contain that commit; its contents are not verified separately. Verifying by recomputing git's own tree hash is later hardening.

## Build key

The key identifies one build of one dependency. It is the SHA-256 of this object, serialised as JSON with sorted keys and no whitespace:

```json
{
  "mud_abi": 1,
  "name": "libpng",
  "source": "git+https://github.com/pnggroup/libpng#<commit>",
  "recipe": "<sha256 of the recipe file, or empty>",
  "options": { "PNG_TESTS": "OFF" },
  "features": [],
  "profile": "<profile key>",
  "deps": { "zlib": "<zlib's build key>" }
}
```

- `mud_abi` is bumped whenever a change to `mud` alters how dependencies are built, which invalidates every entry.
- `profile` is the profile key from [toolchain.md](toolchain.md), computed with the dependency's build type and standard.
- `deps` holds every dependency that was visible to this build, required or optional.

Two projects that need the same build share one entry. A different option, compiler, CMake version or dependency build gives a different entry.

## Building an entry

1. Take the entry's lock (`locks/<key>.lock`). If the entry exists once the lock is held, use it and stop.
2. Configure in `build/<name>-<key>/` with the install prefix set to the final path `store/<name>-<key>/`.
3. Build.
4. Install into `store/<name>-<key>.tmp-<pid>/` with `cmake --install --prefix`.
5. Write `.mud-meta.json` into it.
6. Rename it to `store/<name>-<key>/`. On Windows the rename is retried briefly, because virus scanners hold files open.
7. Release the lock. Delete the scratch build folder when the build succeeded.

Configuring for the final path while installing into a temporary one matters: files that record their own location at configure time, such as `.pc` files, then point at the final path.

A folder ending in `.tmp-<pid>` whose process is gone is left over from a crash and is deleted when next seen.

## Entry metadata: `.mud-meta.json`

```json
{
  "name": "libpng",
  "version": "1.6.50",
  "key": "<full build key>",
  "source": "git+https://github.com/pnggroup/libpng#<commit>",
  "packages": [
    { "find": "PNG", "config": "lib/cmake/PNG", "targets": ["PNG::PNG", "PNG::png_static"] }
  ],
  "default_targets": ["PNG::PNG"],
  "deps": { "zlib": "<key>" },
  "optional_not_found": ["DOXYGEN"]
}
```

Exported targets live here and not in the lockfile, because they vary by platform and options while the lockfile must be identical on every machine.

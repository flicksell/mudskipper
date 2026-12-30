# Continuous integration

This guide builds and tests a `mud` project on GitHub Actions, on Linux, macOS and Windows. The same four steps work on any other service: install `mud`, restore its per-user folder, run `mud test`, save the folder.

## A GitHub Actions workflow

Save this as `.github/workflows/ci.yml`. `MUD_VERSION`, and the same version in the address below it, choose the [release](https://github.com/flicksell/mudskipper/releases) of `mud`: every run then uses that one until you change it.

```yaml
name: CI
on:
  push:
    branches: [main]
  pull_request:

permissions:
  contents: read

env:
  MUD_VERSION: v0.1.1
  MUD_DOWNLOAD_URL: https://github.com/flicksell/mudskipper/releases/download/v0.1.1
  MUD_HOME: ${{ github.workspace }}/mud-home

jobs:
  test:
    strategy:
      fail-fast: false
      matrix:
        os: [ubuntu-24.04, macos-15, windows-2025]
    runs-on: ${{ matrix.os }}
    steps:
      - uses: actions/checkout@v4
        with:
          path: project

      - name: Install mud
        if: runner.os != 'Windows'
        run: |
          curl -fsSL "https://raw.githubusercontent.com/flicksell/mudskipper/$MUD_VERSION/install.sh" | sh
          echo "$HOME/.local/bin" >> "$GITHUB_PATH"

      - name: Install mud (Windows)
        if: runner.os == 'Windows'
        run: |
          irm "https://raw.githubusercontent.com/flicksell/mudskipper/$env:MUD_VERSION/install.ps1" | iex
          "$env:USERPROFILE\.local\bin" >> $env:GITHUB_PATH

      - name: Restore the libraries
        uses: actions/cache@v5
        with:
          path: |
            mud-home/store
            mud-home/src
            mud-home/tools
            mud-home/pins
            mud-home/resolved
          key: mud-${{ matrix.os }}-${{ env.MUD_VERSION }}-${{ hashFiles('project/mud.lock', 'project/mud.toml') }}
          restore-keys: mud-${{ matrix.os }}-${{ env.MUD_VERSION }}-

      - name: Test
        working-directory: project
        run: mud test

      - name: Test the release build
        working-directory: project
        run: mud test --release

      - name: mud.lock is complete
        working-directory: project
        run: git diff --exit-code mud.lock
```

The runners have a compiler and git, and `mud` brings its own CMake and Ninja, so there is nothing else to install.

`mud`'s own repository runs these steps on its [word-count example](../examples/word-count/), which has three libraries, [on the three systems](../.github/workflows/ci-example.yml). With an empty cache the two test steps take 39 s on Linux and 53 s on Windows. With the libraries restored they take 17 s and 38 s, in which only the project itself is compiled.

## What to cache

`mud` keeps everything it can reuse in one folder, which `MUD_HOME` names.

| Folder | Holds | Without it |
|---|---|---|
| `store/` | Built libraries | Every library is built again |
| `src/` | Their sources | They are fetched again |
| `tools/` | CMake and Ninja | They are downloaded again |
| `pins/`, `resolved/` | Notes on commits checked and on what each library needs | The next build works them out again |

A built library is used again only when its compiler, options, source and dependencies are the same, so a runner with an updated compiler builds the libraries anew. Keep a cache for each runner image, as the keys above do: `mud` does not record which Linux distribution a library was built on.

### When the cache is damaged

`mud` finds a file that is missing or cut short, builds that library again and says so in a warning. A cache that was restored whole under its key is not saved again, so the warning, or an error, comes back in each run. Delete the cache, on the repository's *Actions* page under *Caches* or with `gh cache delete --all`: the next run saves a new one.

## Keep the build reproducible

- Commit `mud.lock`. With it, a build uses the pinned commits and never fetches the index.
- `mud test` adds a missing pin to `mud.lock` instead of failing. To catch a forgotten commit, check afterwards that the file is unchanged: `git diff --exit-code mud.lock`.
- An existing CMake project without `from-machine` in its `mud.toml` takes nothing from the runner but its compiler and platform. With `from-machine`, install the listed packages in a step before the build.

## System packages

Libraries that open windows or play sound need the system's development packages on Linux. Install them before the test step, as in [Cross-platform settings](cross-platform.md#libraries-that-come-from-the-system).

## In a container image

Build in one stage, with `mud`'s folder in a cache mount, and copy the program into the next. After an edit, only your own code is compiled again:

```dockerfile
FROM debian:stable AS build
RUN apt-get update && apt-get install -y build-essential git curl
RUN curl -fsSL https://raw.githubusercontent.com/flicksell/mudskipper/main/install.sh | MUD_INSTALL_DIR=/usr/local/bin sh
WORKDIR /src
COPY . .
RUN --mount=type=cache,target=/root/.mud mud build --release

FROM debian:stable-slim
COPY --from=build /src/.mud/build/release/bin/hello /hello
CMD ["/hello"]
```

Put `.mud/` into `.dockerignore`. When a container builds in a folder of your machine, as a development container does, run it as your own user (`docker run -u $(id -u):$(id -g) -e HOME=/tmp ...`). Else `.mud/` belongs to root, and `mud` outside the container says that it cannot write there.

## Tokens for private repositories

Do not put a token into `mud.toml`. Let git add it on the runner, from a secret:

```yaml
      - name: Private libraries
        shell: bash
        env:
          TOKEN: ${{ secrets.LIBRARIES_TOKEN }}
        run: git config --global url."https://$TOKEN@github.com/".insteadOf "https://github.com/"
```

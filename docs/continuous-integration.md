# Build and test on GitHub Actions

This page has a workflow that builds your project and runs its tests on Linux, macOS and Windows, each time you push. On another service, do the same: install `mud`, run `mud test`, and keep `mud`'s folder for the next run.

## A GitHub Actions workflow

Save this as `.github/workflows/ci.yml`:

```yaml
name: CI
on:
  push:
    branches: [main]
  pull_request:

permissions:
  contents: read

env:
  MUD_VERSION: v0.1.2
  MUD_DOWNLOAD_URL: https://github.com/flicksell/mudskipper/releases/download/v0.1.2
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

The machines have a compiler and git already, so there is nothing else to install.

- **To upgrade `mud`,** change the version in both places at the top. Until then, every run uses this one.
- **Commit `mud.lock`.** The last step fails if you forgot to, so that every run builds the same versions.
- **If a library needs a package of the system,** such as the window system on Linux, install it in a step before the tests. The library's page in the [index](../index/libraries/) has the command.

## What to cache

Compiling your libraries can take minutes. The workflow keeps them for the next run, which then compiles only your own code. `MUD_HOME` says where `mud` puts them, and these are the folders worth keeping:

| Folder | Holds |
|---|---|
| `store/` | Compiled libraries |
| `src/` | Their source code |
| `tools/` | CMake and Ninja |
| `pins/`, `resolved/` | Notes that save time |

Keep a cache for each kind of machine, as the workflow does. A library that was compiled on one Linux system may not work on another.

### When the cache is damaged

If the same warning or error about a damaged library comes back in every run, delete the cache: on your repository's *Actions* page under *Caches*, or with `gh cache delete --all`.

## In a container

This builds your program in one image and copies it into a smaller one. The cache keeps your libraries between builds:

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

Put `.mud/` into `.dockerignore`.

If the container works in a folder of your own machine, run it as yourself, with `docker run -u $(id -u):$(id -g) -e HOME=/tmp ...`. Otherwise the files in `.mud/` belong to root, and you can't build outside the container.

## Private repositories

Keep the token in a secret, and give it to git before you build:

```yaml
      - name: Private libraries
        shell: bash
        env:
          TOKEN: ${{ secrets.LIBRARIES_TOKEN }}
        run: git config --global url."https://$TOKEN@github.com/".insteadOf "https://github.com/"
```

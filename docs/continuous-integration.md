# Continuous integration

This guide builds and tests a `mud` project on GitHub Actions, on Linux, macOS and Windows. The same four steps work on any other service: build `mud`, restore its per-user folder, run `mud test`, save the folder.

## A GitHub Actions workflow

Save this as `.github/workflows/ci.yml`. There is no released binary to download, so the workflow builds `mud` from source and keeps the result in a cache. Set `MUD_COMMIT` to the commit of `mudskipper` you want to use; `git ls-remote https://github.com/flicksell/mudskipper main` prints the newest.

```yaml
name: CI
on:
  push:
    branches: [main]
  pull_request:

permissions:
  contents: read

env:
  MUD_COMMIT: "<40-character commit of mudskipper>"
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

      - name: Restore mud
        id: mud
        uses: actions/cache@v4
        with:
          path: mud-bin
          key: mud-bin-${{ matrix.os }}-${{ env.MUD_COMMIT }}

      - name: Get the source of mud
        if: steps.mud.outputs.cache-hit != 'true'
        uses: actions/checkout@v4
        with:
          repository: flicksell/mudskipper
          ref: ${{ env.MUD_COMMIT }}
          path: mudskipper

      - name: Build mud
        if: steps.mud.outputs.cache-hit != 'true' && runner.os != 'Windows'
        run: |
          command -v ninja || if [ "$RUNNER_OS" = macOS ]; then brew install ninja; else sudo apt-get update && sudo apt-get install -y ninja-build; fi
          cmake -S mudskipper -B mudskipper/build -G Ninja -DCMAKE_BUILD_TYPE=Release
          cmake --build mudskipper/build --target mud
          mkdir mud-bin && cp mudskipper/build/mud mud-bin/

      - name: Build mud (Windows)
        if: steps.mud.outputs.cache-hit != 'true' && runner.os == 'Windows'
        shell: pwsh
        run: |
          if (-not (Get-Command ninja -ErrorAction SilentlyContinue)) { choco install ninja --no-progress -y }
          $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
          $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
          cmd /d /c "`"$vs\VC\Auxiliary\Build\vcvarsall.bat`" x64 >nul && cmake -S mudskipper -B mudskipper/build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl && cmake --build mudskipper/build --target mud"
          if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
          New-Item -ItemType Directory mud-bin | Out-Null
          Copy-Item mudskipper/build/mud.exe mud-bin/

      - name: Restore the libraries
        uses: actions/cache@v4
        with:
          path: |
            mud-home/store
            mud-home/src
            mud-home/tools
            mud-home/pins
            mud-home/resolved
          key: mud-home-${{ matrix.os }}-${{ env.MUD_COMMIT }}-${{ hashFiles('project/mud.lock', 'project/mud.toml') }}
          restore-keys: mud-home-${{ matrix.os }}-${{ env.MUD_COMMIT }}-

      - name: Test
        working-directory: project
        run: ../mud-bin/mud test

      - name: Test the release build
        working-directory: project
        run: ../mud-bin/mud test --release
```

This workflow has not been run as a whole. The steps that build `mud` are the ones the repository's own [examples workflow](../.github/workflows/examples.yml) runs on these three systems.

## What to cache

`mud` keeps everything it can reuse in one folder, which `MUD_HOME` names.

| Folder | Holds | Without it |
|---|---|---|
| `store/` | Built libraries | Every library is built again |
| `src/` | Their sources | They are fetched again |
| `tools/` | CMake and Ninja | They are downloaded again |
| `pins/`, `resolved/` | Notes on commits checked and on what each library needs | The next build works them out again |

A built library is used again only when its compiler, options, source and dependencies are the same, so a runner with an updated compiler builds the libraries anew. Keep a cache for each runner image, as the keys above do: `mud` does not record which Linux distribution a library was built on.

## Keep the build reproducible

- Commit `mud.lock`. With it, a build uses the pinned commits and never fetches the index.
- `mud test` adds a missing pin to `mud.lock` instead of failing. To catch a forgotten commit, check afterwards that the file is unchanged: `git diff --exit-code mud.lock`.
- An existing CMake project without `from-machine` in its `mud.toml` takes nothing from the runner but its compiler and platform. With `from-machine`, install the listed packages in a step before the build.

## System packages

Libraries that open windows or play sound need the system's development packages on Linux. Install them before the test step, as in [Cross-platform settings](cross-platform.md#libraries-that-come-from-the-system).

## Tokens for private repositories

Do not put a token into `mud.toml`. Let git add it on the runner, from a secret:

```yaml
      - name: Private libraries
        shell: bash
        env:
          TOKEN: ${{ secrets.LIBRARIES_TOKEN }}
        run: git config --global url."https://$TOKEN@github.com/".insteadOf "https://github.com/"
```

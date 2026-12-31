# Install, upgrade and uninstall

`mud` is one program. The quickest way to install it is the script in [Getting started](getting-started.md#install); this page has the other ways, and how to upgrade and uninstall.

## With a package manager

[Homebrew](https://brew.sh), on macOS and Linux:

```sh
brew install flicksell/mud/mud
```

[Scoop](https://scoop.sh), on Windows:

```powershell
scoop bucket add mud https://github.com/flicksell/scoop-mud
scoop install mud
```

Install `mud` in one way only. If you have two copies, the first one on your `PATH` runs.

## What the script does

It downloads the newest [release](https://github.com/flicksell/mudskipper/releases), checks it and puts `mud` into `~/.local/bin`. It needs no administrator and changes nothing else. If that folder isn't on your `PATH`, the script prints the line that adds it.

To use another folder, set `MUD_INSTALL_DIR` before you run the script.

## Upgrade

| Installed with | Run |
|---|---|
| The script | The script again |
| Homebrew | `brew upgrade mud` |
| Scoop | `scoop update mud` |

Your projects keep their library versions. A new `mud` may compile your libraries once more, and tells you when it does.

## Uninstall

Delete the program, and the folder where `mud` keeps the libraries it built. On macOS and Linux:

```sh
chmod -R u+w ~/.mud && rm -rf ~/.mud
rm ~/.local/bin/mud         # or: brew uninstall mud
```

On Windows, in PowerShell:

```powershell
Remove-Item -Recurse -Force "$env:LOCALAPPDATA\mud"
Remove-Item "$env:USERPROFILE\.local\bin\mud.exe"    # or: scoop uninstall mud
```

If you [moved the folder](how-it-works.md#move-the-folder), delete it where it is now. Each project also has a `.mud/` folder that you can delete.

## Build `mud` from source

You need CMake 3.28, Ninja, git and a C++23 compiler: GCC 13, Clang 19, Apple Clang 16 or MSVC 19.38, or newer. On Windows, use the *x64 Native Tools Command Prompt for VS*.

```sh
git clone https://github.com/flicksell/mudskipper
cd mudskipper
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target mud
```

Copy `build/mud` (`build\mud.exe` on Windows) to a folder on your `PATH`. On macOS, delete an older copy there first, or the system stops the new one with `Killed: 9`.

# Give your program or library to others

How do you get your program, or your library, out of the build folder and onto a machine? `mud install` puts it into a folder that works without `mud`:

```mud
$ mud install --prefix dist
 Configuring hello v0.1.0 (release)
    Building hello v0.1.0 (release)
[1/2] Building CXX object src/main.cpp.o
[2/2] Linking CXX executable bin/hello
    Finished release in 1.32s, isolated
  Installing `hello` in /home/me/hello/dist
  Installing bin/hello
```

Copy `dist` to another machine with the same system, and `dist/bin/hello` starts there. This makes a release build. (To install `mud` itself, see [Install, upgrade and uninstall](install.md).)

If your project has a file such as `LICENSE` or `COPYING`, it goes along, into `share/licenses/`. Tests stay behind. If it has public headers in `include/`, it is a library as well, and [that](#a-library) goes along, too.

When you run the command again, files that your project no longer has are deleted from `dist`, unless you changed them there. After `mud clean`, start with an empty folder, because `mud` no longer knows what it put there.

Git doesn't know that `dist` is only a copy. Add `dist/` to your `.gitignore`.

## A program that needs other files

- **Shared libraries** that `mud` built, or whose [compiled files](from-machine.md#compiled-files-from-a-vendor) you have, are copied too, and your program finds them.
- **Libraries of your machine** are not copied. `mud` names each one, because the other machine needs it as well.
- **On Windows,** the other machine needs Microsoft's C++ runtime, unless you [put it into your program](cross-platform.md#programs-that-need-no-visual-c-redistributable).
- **Your own files,** such as images, go along when your program [names them in `files`](new-project.md#files-your-program-opens). They are beside it again, in `bin/`.

## A program with windows

On macOS, a program with [`gui = true`](manifest.md#a-program-with-windows) is an application, with its files and shared libraries inside:

```mud
$ mud install --prefix dist
...
  Installing `game` in /Users/me/game/dist
  Installing Game.app
```

You can move `Game.app` anywhere. `mud` doesn't sign it. A Mac warns people who download an application that isn't signed and notarized by Apple.

On Windows and Linux it is installed like any other program.

## A library

In the project of a library, the same command installs what people need to use it, with CMake or without:

```mud
$ mud install --prefix dist
...
  Installing `calc` in /home/me/calc/dist
  Installing lib/libcalc.a
  Installing lib/cmake/calc/ (4 files)
  Installing lib/pkgconfig/calc.pc
  Installing include/calc/ (1 file)
```

In their own CMake project, they write:

```cmake
find_package(calc 0.1 REQUIRED)
target_link_libraries(app PRIVATE calc::calc)
```

and tell CMake where your library is, with `-DCMAKE_PREFIX_PATH=<folder>`. Without CMake, `pkg-config --cflags --libs calc` prints the compiler flags, once `PKG_CONFIG_PATH` names the folder's `lib/pkgconfig`.

**Libraries that yours uses** are not in the folder. People need to have them, and CMake tells them which one is missing. If only your sources use a library that has nothing but headers, `build.cmake` can take it off the list:

```cmake
get_target_property(links calc INTERFACE_LINK_LIBRARIES)
list(REMOVE_ITEM links nlohmann_json::nlohmann_json)
set_target_properties(calc PROPERTIES INTERFACE_LINK_LIBRARIES "${links}")
```

**A debug build** can go into the same folder: run the command again with `--profile dev`. With Visual C++, people need both.

## Into the system

`--prefix` takes any folder, such as `/usr/local`. If only an administrator can write there, or if you make a Linux package, collect the files in a folder of your own first:

```sh
DESTDIR=stage mud install --prefix /usr/local
```

The files are then in `stage/usr/local`, ready to copy.

`mud` doesn't make archives or installers yet, and has no command to uninstall: see [Limits](limits.md#your-project).

### Which entry has which module

This entry is `qtbase`: Core, Gui, Widgets, Network, Concurrent, Xml, OpenGL, PrintSupport, Test and DBus. Qt's other repositories are entries of their own, and each needs its own `mud add`:

| Modules | Entry |
|---|---|
| Svg, SvgWidgets | [qtsvg](qtsvg.md) |
| Qml, Quick and Quick Controls | [qtdeclarative](qtdeclarative.md) |
| Multimedia, SpatialAudio | [qtmultimedia](qtmultimedia.md) |
| Linguist tools, UiTools, Designer, Help | [qttools](qttools.md) |
| Core5Compat | [qt5compat](qt5compat.md) |
| ShaderTools | [qtshadertools](qtshadertools.md) |
| WebSockets | [qtwebsockets](qtwebsockets.md) |
| TGA, TIFF, WebP and other image formats | [qtimageformats](qtimageformats.md) |

`find_package(Qt6 COMPONENTS Core Svg)` works across them once both are added. Qt WebEngine, WebChannel and NetworkAuth are not in the index. Qt Sql is switched off.

### Linux: the window system comes from the machine

`mud` never builds X11, Wayland, OpenGL, EGL or D-Bus: Qt looks for the development packages of your distribution when it is built. **It leaves out a window system it does not find, and the build does not fail: without the XCB packages Qt has no X11 support.** Install them before the first build.

The measured Linux machine had Wayland, EGL, OpenGL, D-Bus and the X11 libraries, but not XCB. So what is measured is that Qt builds, that a program with Qt Core runs and that one with Qt Widgets runs without a display ([qttools](qttools.md)), not that a window opens on X11. A project that needed one of Qt's XCB headers did not build there ([QtScrcpy](../notes/held-out-projects.md#n3-the-stores-qt-refuses-its-own-widgets-module-1-project-2-project-systems-and-behind-others)).

### Also worth knowing

- **It takes a while.** The measured runs, Qt and its small program together, took 32 minutes on Linux, 17 on macOS and 21 on Windows, on GitHub's runners. After that it is in the store.
- **No TLS from OpenSSL unless you add it.** Qt looks for OpenSSL as optional, and `mud` gives a library only the optional ones your project names: `mud add openssl`.
- **macOS may need the whole of Xcode.** In a check on a Mac with only the command line tools, Qt's configure stopped with "Can't determine Xcode version" ([acceptance checks](../notes/acceptance.md#3-registryqttoml-fails-on-command-line-tools-only-macos-hosts)). The measured machine has Xcode.

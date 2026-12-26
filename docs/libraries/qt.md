### Which entry has which module

This entry is `qtbase`: Core, Gui, Widgets, Network, Concurrent, Xml, Sql, OpenGL, PrintSupport, Test and DBus. Qt's other repositories are entries of their own, and each needs its own `mud add`:

| Modules | Entry |
|---|---|
| Svg, SvgWidgets | [qtsvg](qtsvg.md) |
| Qml, Quick and Quick Controls | [qtdeclarative](qtdeclarative.md) |
| Multimedia, SpatialAudio | [qtmultimedia](qtmultimedia.md) |
| Linguist tools, UiTools, Designer, Help | [qttools](qttools.md) |
| Core5Compat | [qt5compat](qt5compat.md) |
| ShaderTools | [qtshadertools](qtshadertools.md) |
| WebSockets | [qtwebsockets](qtwebsockets.md) |
| WebChannel | [qtwebchannel](qtwebchannel.md) |
| NetworkAuth | [qtnetworkauth](qtnetworkauth.md) |
| SerialPort | [qtserialport](qtserialport.md) |
| Bluetooth, Nfc | [qtconnectivity](qtconnectivity.md) |
| Charts | [qtcharts](qtcharts.md) |
| Graphs | [qtgraphs](qtgraphs.md) |
| TGA, TIFF, WebP and other image formats | [qtimageformats](qtimageformats.md) |

`find_package(Qt6 COMPONENTS Core Svg)` works across them once both are added. Qt WebEngine and Positioning are not in the index. Qt Sql comes with SQLite; its drivers for PostgreSQL and MySQL are not built on Windows.

### Linux: the window system comes from the machine

`mud` never builds X11, Wayland, OpenGL, EGL or D-Bus: Qt looks for the development packages of your distribution when it is built. **It leaves out a window system it does not find, and the build does not fail: without the XCB packages Qt has no X11 support.** `mud` names the libraries it looked for and did not find in a warning when it builds Qt, and again when a build of yours fails for one of its headers. Install their packages (Debian and Ubuntu: `libxcb-cursor-dev` and the like), and the next build makes Qt again with them.

The measured Linux machine had Wayland, EGL, OpenGL, D-Bus and the X11 libraries, but not XCB. So what is measured is that Qt builds, that a program with Qt Core runs and that one with Qt Widgets runs without a display ([qttools](qttools.md)), not that a window opens on X11. A project that needed one of Qt's XCB headers did not build there ([QtScrcpy](../notes/held-out-projects.md#n3-the-stores-qt-refuses-its-own-widgets-module-1-project-2-project-systems-and-behind-others)).

### Also worth knowing

- **It takes a while.** The measured runs, Qt and its small program together, took 28 minutes on Linux, 21 on macOS and 17 on Windows, on GitHub's runners. After that it is in the store.
- **No TLS from OpenSSL unless you add it.** Qt looks for OpenSSL as optional, and `mud` gives a library only the optional ones your project names: `mud add openssl`.
- **macOS may need the whole of Xcode.** In a check on a Mac with only the command line tools, Qt's configure stopped with "Can't determine Xcode version" ([acceptance checks](../notes/acceptance.md#3-registryqttoml-fails-on-command-line-tools-only-macos-hosts)). The measured machine has Xcode.

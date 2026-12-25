---
description: Application framework with widgets, networking, SQL and painting (the qtbase modules)
licence: LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only OR commercial
categories: GUI, Networking
homepage: https://www.qt.io
documentation: https://doc.qt.io/qt-6/
apt: xorg-dev libx11-xcb-dev libxcb-cursor-dev libxcb-glx0-dev libxcb-icccm4-dev libxcb-image0-dev libxcb-keysyms1-dev libxcb-randr0-dev libxcb-render-util0-dev libxcb-shape0-dev libxcb-shm0-dev libxcb-sync-dev libxcb-xfixes0-dev libxcb-xinerama0-dev libxcb-xkb-dev libxkbcommon-dev libxkbcommon-x11-dev libwayland-dev libegl-dev libgl-dev libdbus-1-dev
---

## What you get

- **On:** Core, Gui, Widgets, Network, Concurrent, Xml, Sql with SQLite, OpenGL, PrintSupport, Test and DBus, static.
- **From the system:** TLS on macOS (Secure Transport) and Windows (Schannel). On Linux there is none until you add OpenSSL.
- **From copies inside Qt:** FreeType, HarfBuzz, PCRE2, libpng, libjpeg and zlib.
- **Off:** frameworks on macOS, `windeployqt`, and the PostgreSQL driver on Windows.

## If you need more

| For | Add | Set | Note |
|---|---|---|---|
| SVG | qtsvg | | |
| QML, Qt Quick, Controls | qtdeclarative | | |
| Audio and video | qtmultimedia | | |
| Translations, Designer, UiTools | qttools | | |
| Charts | qtcharts | | |
| Graphs | qtgraphs | | |
| WebSocket | qtwebsockets | | |
| WebChannel | qtwebchannel | | |
| Serial ports | qtserialport | | |
| Bluetooth, NFC | qtconnectivity | | |
| OAuth | qtnetworkauth | | |
| TIFF, WebP, TGA images | qtimageformats | | |
| Shader tools | qtshadertools | | |
| Code moved over from Qt 5 | qt5compat | | |
| HTTPS on Linux | openssl | `INPUT_openssl = "linked"` | Without the setting Qt loads the machine's OpenSSL when the program runs, not the one you added. |
| PostgreSQL in Qt Sql | libpq | | Linux and macOS. The recipe switches the driver off on Windows. |
| Installed fonts on Linux | fontconfig | | Without it Qt does not see the fonts of the system. |
| Unicode collation and code pages | icu | | Linux and macOS. |

`find_package(Qt6 COMPONENTS Core Svg)` works across the modules once each is added. Qt WebEngine and Positioning are not in the mud index.

## Platforms

- **Linux:** `mud` never builds X11, Wayland, OpenGL or D-Bus. Qt leaves out a window system whose headers it does not find **and the build does not fail**: without the XCB packages there is no X11 support. `mud` names what was missing in a warning.
- **Linux, what was measured:** the machine had Wayland, EGL, OpenGL and D-Bus, but not XCB. A program with Qt Core and one with Qt Widgets ran without a display. That a window opens on X11 has not been measured.
- **macOS:** on a Mac with only the command line tools, Qt's configure stopped with "Can't determine Xcode version". The measured machine has the whole of Xcode.

## Warnings

- **LGPL and static linking.** This recipe builds Qt static. Under the LGPL, whoever gets your program must be able to relink it with another Qt, so ship your object files or your source, or hold a commercial licence. Read Qt's own terms before you distribute.
- **The first build is long and large.** The times and the disk space are in the table of platforms. Later projects take it from the store.
- **Every module must have the same version.** The Qt entries move together; do not pin one of them alone.

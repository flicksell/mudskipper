---
description: Windows, input, audio and 2D rendering for games and multimedia programs
licence: Zlib
categories: User interface, Game development, Audio
homepage: https://www.libsdl.org
documentation: https://wiki.libsdl.org/SDL2/FrontPage
apt: xorg-dev libwayland-dev libxkbcommon-dev libegl-dev libgl-dev libasound2-dev libpulse-dev libudev-dev libdbus-1-dev
dnf: libX11-devel libXext-devel libXrandr-devel libXcursor-devel libXfixes-devel libXi-devel libXScrnSaver-devel wayland-devel libxkbcommon-devel mesa-libEGL-devel mesa-libGL-devel alsa-lib-devel pulseaudio-libs-devel systemd-devel dbus-devel
---

## What you get

- **On:** every subsystem of SDL2, and each video and audio driver whose headers the machine has.
- **Off:** libsamplerate, which SDL2 would otherwise take from the machine when it is there, and the shared library.
- **Two targets:** `SDL2::SDL2`, and `SDL2::SDL2main` for programs that use SDL's own `main`.

## If you need more

| For | Add | Set | Note |
|---|---|---|---|
| PNG and JPEG images | sdl2_image | | WebP, TIFF, AVIF and JPEG XL are off in that recipe. |
| Text from font files | sdl2_ttf | | Without HarfBuzz. |
| Music and sound effects | sdl2_mixer | | MIDI through FluidSynth, module music, Opus and WavPack are off in that recipe. |
| Wayland and X11 windows | | | The packages of the machine, listed under Platforms. SDL2 opens windows on those whose headers it finds. |
| PipeWire | | | `libpipewire-0.3-dev` on Debian and Ubuntu, before SDL2 is built. |
| Better audio resampling | libsamplerate | `SDL_LIBSAMPLERATE = true` `SDL_LIBSAMPLERATE_SHARED = false` | |
| Game controllers over libusb | libusb | `SDL_HIDAPI_LIBUSB = true` | Most controllers work without it. |
| Networking | | | SDL2_net is not in the mud index. [asio](asio.toml) and [enet](enet.toml) are. |
| A new project | sdl3 | | SDL3 takes the place of SDL2, with an API that differs. |

## Platforms

- **Linux:** windows and sound come from the machine. The store keeps what was built with the headers it found; a machine with other headers installed gets a build of its own.
- **macOS:** `libSDL2.a` itself names the frameworks it uses, so a project that links the file directly, without SDL2's target, gets them too.

## Warnings

- **Move the companions together.** The machine's SDL2_mixer is made for the machine's shared SDL2, and CMake refuses to link it beside this static one. Add `sdl2_image`, `sdl2_mixer` and `sdl2_ttf` from the mud index as well when you use them ([a project that met this](../docs/notes/moving-over.md#what-is-left)).
- **SDL's `main`.** On Windows `SDL.h` renames `main`. Link `SDL2::SDL2main`, or call `SDL_SetMainReady()` as the program above does and define `SDL_MAIN_HANDLED`.

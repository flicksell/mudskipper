---
description: Windows, input, audio and 2D and GPU rendering for games
licence: Zlib
categories: User interface, Game development
apt: xorg-dev libwayland-dev libxkbcommon-dev libegl-dev libgl-dev
---

## Use it

- **Without a screen:** `SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy")` before `SDL_Init` draws into memory. The [game-loop](../examples/game-loop/) example does it.

## Platforms

- **Linux:** SDL needs the headers of the window system. Without them the build stops with `SDL could not find X11 or Wayland development libraries on your system`.

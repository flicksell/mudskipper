## Use it

- **Without a screen:** `SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy")` before `SDL_Init` draws into memory. The [game-loop](https://github.com/flicksell/mudskipper/tree/main/examples/game-loop) example does it.

## Platforms

- **Linux:** SDL needs the headers of the window system. Without them the build stops with `SDL could not find X11 or Wayland development libraries on your system`.

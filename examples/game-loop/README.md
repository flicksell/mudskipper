# game-loop

A window with a ball that bounces, drawn with `sdl3`. The ball moves in steps of 1/60 second however fast the screen is.

`mud run` opens the window; close it to stop. `--headless` uses SDL's `dummy` video driver, which draws into memory, so it also runs on a machine without a screen:

```mud
$ mud run -- --headless
...
driver dummy: 300 frames, ball at 104,267 after 4 bounces
```

On Linux, SDL needs the headers of the window system to build. On Debian and Ubuntu:

```sh
sudo apt install xorg-dev libwayland-dev libxkbcommon-dev libegl-dev libgl-dev
```

Look at the loop in `src/main.cpp`: `behind` is the time not yet simulated, and drawing happens once however many steps that takes.

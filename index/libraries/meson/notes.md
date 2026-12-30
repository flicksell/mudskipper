## Use it

This is a program and no library: there is nothing to link. `mud` takes it from here by itself when a library is built with Meson and the machine has none, or one that is too old for it. In a project's own CMake, `find_program(MESON meson)` finds it after `mud add meson`.

## Warnings

- **It is run by the machine's Python,** 3.10 or newer.
- **mud 0.1.0 cannot build it.** It takes no package that installs a program alone, and asks for the machine's Meson.

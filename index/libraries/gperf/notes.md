## Use it

This is a program and no library: there is nothing to link. Building fontconfig runs it, and `mud` takes it from here by itself when the machine has none. In a project's own CMake, `find_program(GPERF gperf)` finds it after `mud add gperf`.

## Warnings

- **mud 0.1.0 cannot build it.** It takes no package that installs a program alone, and asks for the machine's gperf.

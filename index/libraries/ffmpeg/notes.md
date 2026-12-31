## Platforms

- **Linux and macOS:** needs the assembler NASM. The error has the command that installs it.
- **Windows:** `mud` leaves it out, because it doesn't build with Visual C++.
- **For another system, or for both kinds of Mac:** its build knows only the machine it runs on. `mud` refuses it with a toolchain file, and in a project for `arm64;x86_64`.
- **Static only:** you can't ask for a shared library.

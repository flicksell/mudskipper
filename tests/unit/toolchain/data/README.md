# Compiler identification samples

Each file is what a real compiler printed for the command `detect_compiler` runs,
`<compiler> -x c++ -dM -E -include cstddef` on an empty source, unedited.

| File | Compiler | Captured |
|---|---|---|
| `apple-clang-21.0.0-arm64-macos.txt` | Apple Clang 21.0.0, Command Line Tools, macOS 27.2 arm64 | Locally, with `SDKROOT` set from `xcrun --show-sdk-path` |
| `clang-17.0.1-x86_64-linux-libstdcxx.txt` | Clang 17.0.1 on Linux x86-64, default standard library | Compiler Explorer, compiler `clang1701` |
| `clang-21.1.0-x86_64-linux-libcxx.txt` | Clang 21.1.0 on Linux x86-64, with `-stdlib=libc++` | Compiler Explorer, compiler `clang2110` |
| `gcc-13.2-x86_64-linux.txt` | GCC 13.2 on Linux x86-64 | Compiler Explorer, compiler `g132` |

The Compiler Explorer samples were taken on 2026-12-18 through its API
(`POST https://godbolt.org/api/compiler/<id>/compile`), with a source file holding one comment
line, because it refuses an empty one, and every output filter off.

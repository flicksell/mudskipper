---
description: DEFLATE compression, with the zlib and gzip formats
licence: Zlib
categories: Compression
documentation: https://zlib.net/manual.html
---

## What you get

- **On:** the static library.
- **Off:** the shared library.
- **All three names work:** a project may link `ZLIB::ZLIB`, `zlib` or `zlibstatic`; each is this library.

## If you need more

| For | Add | Set | Note |
|---|---|---|---|
| ZIP archives | minizip | | minizip-ng, with the API of the minizip in zlib's `contrib` folder. [libzip](libzip.toml) and [miniz](miniz.toml) are others. |
| More speed | zlib-ng | | A fork of zlib, with names of its own here: it does not answer `find_package(ZLIB)`. |
| Whole buffers, faster | libdeflate | | No streaming. |
| Better compression | zstd | | Another format. |
| tar and many other formats | libarchive | | |

## Warnings

- **On Windows, `find_package(ZLIB)` needs no setting from you.** CMake looks for zlib's static library only when `ZLIB_USE_STATIC_LIBS` is on, and the recipe sets it.

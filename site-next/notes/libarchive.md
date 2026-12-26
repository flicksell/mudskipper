---
description: Reads and writes tar, zip, 7z, cpio and other archives
licence: BSD-2-Clause
categories: Compression
---

## Platforms

- **Windows:** define `LIBARCHIVE_STATIC` in the code that includes `archive.h` (`defines = ["LIBARCHIVE_STATIC"]` in your `mud.toml` target). Without it the headers ask for a DLL, and the link stops at `__imp_archive_read_new`.

---
description: "Collection of C++ libraries: containers, strings, files, networking, parsing, math"
licence: BSL-1.0
categories: Utilities
homepage: https://www.boost.org
documentation: https://www.boost.org/libraries/
---

## What you get

- **On:** every library of Boost that needs nothing from outside, headers and static libraries.
- **Off:** Boost.Python and Boost.MPI, and the parts that need zlib, bzip2, xz, zstd, ICU or OpenSSL until you add those.
- **Linked:** a `mud` project links `Boost::filesystem` unless `mud.toml` names other targets. In a `CMakeLists.txt` you name the components yourself, and `Boost::headers` for the header-only ones.

## If you need more

| For | Add | Set | Note |
|---|---|---|---|
| Other compiled libraries | | `targets = ["Boost::filesystem", "Boost::program_options"]` | They are built already; this only changes what is linked. |
| gzip and zlib streams in Iostreams | zlib | | |
| bzip2 streams in Iostreams | bzip2 | | |
| xz streams in Iostreams | xz | | |
| zstd streams in Iostreams | zstd | `BOOST_IOSTREAMS_ZSTD_TARGET = "zstd::libzstd_static"` | Boost asks for zstd's shared library by default, which the store does not have. |
| TLS in Asio and Beast | openssl | | Both are header-only: link `OpenSSL::SSL` as well. |
| Boost.MySQL, Boost.Redis | openssl | | Boost leaves both out when it finds no OpenSSL. |
| Unicode in Regex and Locale | icu | | |
| A shorter build | | `BOOST_INCLUDE_LIBRARIES = "filesystem;program_options"` | Builds only these and what they need. |
| Boost.Python, Boost.MPI | | | Not available: `mud` has no Python or MPI to give them. |

## Warnings

- **Boost.System is gone.** Boost dropped the `system` component in 1.89, so a project that still asks for it (`COMPONENTS system`) stops with an error that names it. Take the component out, or leave Boost on the machine ([example](../docs/notes/moving-over.md#what-is-left)).
- **Static only.** The recipe sets `Boost_USE_STATIC_LIBS` before a project looks Boost up. A project that sets it to `OFF` because it wants Boost's DLLs gets the static libraries all the same.
- **All of Boost is built,** even for one component, unless you set `BOOST_INCLUDE_LIBRARIES`.

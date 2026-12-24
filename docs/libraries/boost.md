- **Name the components you use.** In a `CMakeLists.txt`, `find_package(Boost REQUIRED COMPONENTS filesystem)` and `Boost::filesystem`; for the header-only libraries, `Boost::headers`. A `mud` project links `Boost::filesystem` unless `mud.toml` says otherwise:

```toml
[dependencies]
boost = { targets = ["Boost::filesystem", "Boost::program_options"] }
```

- **Boost.System is gone.** Boost dropped the `system` component in 1.89, so a project that still asks for it (`COMPONENTS system`) stops with an error that names it. Take the component out, or leave Boost on the machine ([example](../notes/moving-over.md#what-is-left)).
- **Static only.** The entry sets `Boost_USE_STATIC_LIBS` before a project looks Boost up. A project that sets it to `OFF` because it wants Boost's DLLs gets the static libraries all the same.
- **All of Boost is built,** which took about four minutes on GitHub's Linux and macOS runners.
- **Optional libraries.** In the measured Linux build Boost looked for zlib, bzip2, liblzma, zstd, ICU and OpenSSL and did without them. To give it one, name it in your project (`mud add zlib`).

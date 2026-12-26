---
description: "Protocol Buffers: Google's data format, its compiler protoc and the C++ runtime"
licence: BSD-3-Clause
categories: Serialization
homepage: https://protobuf.dev
documentation: https://protobuf.dev/getting-started/cpptutorial/
---

## What you get

- **On:** `libprotobuf`, the lite runtime, upb and the `protoc` compiler.
- **Off:** tests, conformance tests and examples.
- **Without until you add it:** zlib, which `GzipInputStream` and `GzipOutputStream` need.

## If you need more

| For | Add | Set | Built | Note |
|---|---|---|---|---|
| C++ from your `.proto` files | | | [protobuf-messages](../examples/protobuf-messages/) | Call `protobuf_generate` in `build.cmake`; the example is the whole project. |
| Services and remote calls | grpc | | | |
| Compressed streams | zlib | | | |
| The lite runtime | | `targets = ["protobuf::libprotobuf-lite"]` | | For messages with `option optimize_for = LITE_RUNTIME;`. |

## Warnings

- **Generated code and runtime must match.** Use the `protoc` this package brings, not one from the machine: files written by another version do not compile.

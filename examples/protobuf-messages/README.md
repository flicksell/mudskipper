# protobuf-messages

Writes an address book as Protocol Buffers bytes and reads it back. The C++ classes are generated from `proto/address_book.proto` during the build.

```mud
$ mud run
...
[1/4] Running cpp protocol buffer compiler on .../proto/address_book.proto
...
66 bytes: {"people":[{"name":"Ada Lovelace","email":"ada@example.com","phones":["+44 20 7946 0001"]},{"name":"Alan Turing"}]}
```

The first build is long, six to eighteen minutes on GitHub's machines and slowest on Windows: it builds `protobuf`, its compiler `protoc` and `abseil` from source. After that they are in the store for every project.

Look at:

- `build.cmake`: `protobuf_generate` comes with `protobuf`, and runs the `protoc` of the same version. Nothing needs to be installed.
- Add a field to `address_book.proto` and run `mud build`: the classes are generated again, and what includes them is compiled.

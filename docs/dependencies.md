# Add libraries

Find a library, add it with `mud add`, and include its headers. This page also shows how to choose a version, update and remove.

## Find a library

```mud
$ mud search json
cereal         1.3.2   cmake     C++11 serialization to binary, JSON and XML, header-only
cjson          1.7.19  cmake     JSON parser and writer in C
glaze          9.1.0   cmake     JSON and binary serialization for C++23 through reflection, header-only
json-c         0.19    cmake     JSON parser and writer in C, with reference-counted objects
jsoncons       1.10.0  cmake     JSON, CBOR, MessagePack and CSV for C++, with JSONPath and JSON Schema
jsoncpp        1.9.8   cmake     JSON parser and writer for C++ that can keep comments
jwt-cpp        0.7.3   cmake     Creates and verifies JSON Web Tokens, header-only
nlohmann-json  3.12.0  cmake     JSON for C++ with the feel of a standard container, header-only
rapidjson      1.1.0   cmake     JSON parser and writer for C++, header-only
reflect-cpp    0.27.1  cmake     Reads and writes C++20 structs as JSON, YAML, TOML and more
simdjson       5.4.1   cmake     JSON parser for C++ that uses SIMD instructions
yyjson         0.13.0  cmake     JSON parser and writer in C
```

The libraries you can add by name are called the index. Each one has a page in the [library index](../index/libraries/): how to use it, which systems it works on, and what it needs installed first, if anything. In the terminal, `mud info fmt` shows its versions and what it needs.

If yours isn't there, `mud` can [take it from its git repository](adding-libraries.md). You can also [use one that is already on your machine](from-machine.md), such as a vendor's SDK.

## Add it

```mud
$ mud add fmt
    Updating index from https://github.com/flicksell/mudskipper-index (main)
      Adding fmt 12.2.1 to dependencies
```

Include its headers, and run `mud build`. The library is downloaded, compiled and linked for you, together with any other libraries it needs. You can add several at once: `mud add fmt nlohmann-json`.

`mud add` wrote a line into `mud.toml`. You can write it yourself, too:

```toml
[dependencies]
fmt = "12.2.1"
zlib = "*"
```

`"*"` means the newest version.

### For tests only

```mud
$ mud add doctest --dev
```

Only your tests are linked with it. Someone who uses your library never downloads it.

## Choose a version

`mud add` takes the newest version. For another one, name it: `mud add fmt@11.2.0`.

Your program has one copy of each library. If a library you use needs a newer version than you asked for, `mud` takes the newer one and tells you:

```
     Raising zlib 1.3.1 to 1.4, which mylib asks for
```

When the two versions may not work with each other's code, `mud` stops instead:

```
error: mud.toml asks for `fmt` 11.2.0 and `mylib` for 12.2.1, and code written for one may not work with the other
  help: a build has one version of a library: use versions of the two that go together, or build both with 12.2.1: mud update fmt@12.2.1
```

You can also [decide the version yourself](library-settings.md#change-a-library-that-another-one-brings).

## Update

Your libraries stay at the same version until you ask for a newer one. The exact versions are in `mud.lock`, which you commit with your code.

```mud
$ mud update
    Updating tinymath cf773844d6 -> 37a2e2132b
$ mud update
    Updating nothing: mud.lock is up to date
```

`mud update fmt` updates one library. Build and run your tests afterwards.

### Breaking releases

`mud update` doesn't take a release that may break your code. It tells you about it, and you decide:

```text
    Updating nothing: mud.lock is up to date
   Available fmt 12.2.1, which may break code written for 11.2.0: `mud update fmt@12.2.1` takes it
```

A release may break your code when its first number changes, or its second while the first is still 0. The same command also goes back to an older version, if `mud.toml` allows it.

### Withdrawn versions

A version that turns out to be broken or unsafe is withdrawn: nobody new gets it. If you have it already, your project still builds, and you see a warning:

```
warning: `greet` 1.3.0 is withdrawn: it writes past the end of its buffer (`mud update greet` takes another version)
```

## Remove

```mud
$ mud remove fmt
    Removing fmt from dependencies
```

## See what you use

```mud
$ mud status
Package  From                        To move it to mud
fmt      mud store 12.2.1, isolated
$ mud tree
hello v0.1.0
  fmt 12.2.1
$ mud tree --why fmt
hello v0.1.0 -> fmt 12.2.1
```

`mud tree` shows which library brought which others, and `--why` how a library got into your project. Build once first.

## Use a shared library

Libraries are linked into your program, so it is one file. If you need a separate one (`.so`, `.dylib` or `.dll`), for example because the library's licence asks for it, say so:

```toml
[dependencies]
fmt = { version = "12.2.1", options = { BUILD_SHARED_LIBS = true } }
```

[Shared libraries](library-settings.md#shared-libraries) says what to do when you give the program to someone else.

## Work offline

`mud` needs the network only to download something new. Once everything in `mud.lock` has been downloaded, you can build without it.

## Private repositories

`mud` downloads with `git` and your own git settings, so your SSH keys and saved logins work. Don't put a password or a token into `mud.toml`: `mud` refuses it, because you share that file. On a build server, give the token to git:

```sh
git config --global url."https://<token>@git.example.com/".insteadOf "https://git.example.com/"
```

If an archive needs a login, put it into `~/.netrc`:

```text
machine files.example.com login ada password <token>
```

## What you get

- **On:** libssl and libcrypto, all protocols and algorithms OpenSSL builds by default.
- **Off:** the `openssl` program, loadable modules (so no FIPS provider), tests and manuals. On Windows also the assembly code, so that no NASM is needed.
- **Set for you:** `--api=3.0`. Everything in OpenSSL 4 is built, but your code sees the deprecation warnings of OpenSSL 3.0 only.

## If you need more

| For | Add | Set | Note |
|---|---|---|---|
| HTTPS requests | curl | | Built with this OpenSSL on Linux and macOS. On Windows curl uses the system's TLS. |
| An HTTPS server or client in C++ | cpp-httplib | | Define `CPPHTTPLIB_OPENSSL_SUPPORT` in your target. |
| Signed tokens (JWT) | jwt-cpp | | |
| SSH | libssh2 | | Uses OpenSSL on Linux and macOS, the system's cryptography on Windows. |
| A smaller TLS library | mbedtls | | Takes the place of OpenSSL, with an API of its own. |

OpenSSL has no CMake options: its features are arguments of `Configure`. To change them (a FIPS provider, `enable-ktls`, zlib compression), copy the `[commands]` table below into your `mud.toml` under `[dependencies.openssl.commands]` and edit it there.

## Platforms

- **Windows:** `Configure` is a Perl program. After installing Strawberry Perl, open a new terminal; `mud doctor` checks for it.
- **For another system, or for both kinds of Mac:** its build knows only the machine it runs on. `mud` refuses it with a toolchain file, and in a project for `arm64;x86_64`.
- **Static only:** you can't ask for a shared library.

## Warnings

- **The first build on Windows is the slowest.** Visual Studio's `nmake` compiles one file at a time. The result stays in the store, so a machine does this once for each version and build type.
- **OpenSSL 4 removed functions that older code calls.** gRPC 1.86 does not compile against it and brings its own TLS library ([grpc](../grpc)).
- **Certificates come from your program.** OpenSSL looks for trusted certificates in the folder it was configured with, which here is inside `mud`'s store and empty. Name a file or folder with `SSL_CTX_load_verify_locations`, or set `SSL_CERT_FILE`.
- **Either C runtime on Windows.** The libraries name no runtime, so they link into a `/MD` and a `/MT` program.

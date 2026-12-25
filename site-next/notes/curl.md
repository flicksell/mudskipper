---
description: Client for HTTP, HTTPS, FTP, SMTP, MQTT and other protocols (libcurl)
licence: curl
categories: Networking, Web
homepage: https://curl.se
documentation: https://curl.se/libcurl/c/
---

## What you get

- **On:** libcurl with HTTPS: OpenSSL on Linux and macOS, the system's Schannel on Windows.
- **Off:** the `curl` program and its manual, LDAP, and the public suffix list.
- **Without until you add it:** HTTP/2, compressed responses, SFTP. curl looks for the libraries these need and does without the ones your project does not name.

## If you need more

| For | Add | Set | Note |
|---|---|---|---|
| gzip and deflate responses | zlib | | |
| Brotli responses | brotli | | |
| Zstandard responses | zstd | | |
| HTTP/2 | nghttp2 | | |
| HTTP/3 | | | Not available: ngtcp2 and nghttp3 are not in the mud index. |
| SFTP and SCP | libssh2 | | |
| OpenSSL on Windows | openssl | `windows.CURL_USE_OPENSSL = true` `windows.CURL_USE_SCHANNEL = false` | |
| mbedTLS in place of OpenSSL | mbedtls | `CURL_USE_MBEDTLS = true` `CURL_USE_OPENSSL = false` | |
| Asynchronous DNS with c-ares | c-ares | `ENABLE_ARES = true` | curl resolves in a thread without it. |
| International domain names | | `macos.USE_APPLE_IDN = true` `windows.USE_WIN32_IDN = true` | On Linux they need libidn2, which is not in the mud index. |
| No TLS at all | | `CURL_ENABLE_SSL = false` | |
| A C++ interface | cpr | | |

To see what a build has, call `curl_version()`: it names each library curl was built with.

## Warnings

- **Trusted certificates on Linux and macOS** are the file curl finds on the machine that builds it, such as `/etc/ssl/certs/ca-certificates.crt`. A program that runs elsewhere should set `CURLOPT_CAINFO`.
- **Built with OpenSSL,** the package also has the target `CURL::OpenSSL_Crypto`. You do not need to link it.

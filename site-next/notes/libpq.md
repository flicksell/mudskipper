---
description: PostgreSQL's client library for C
licence: PostgreSQL
categories: Databases
documentation: https://www.postgresql.org/docs/current/libpq.html
winget: StrawberryPerl.StrawberryPerl
pip: meson
---

## What you get

- **On:** the client library with password and SCRAM authentication, and TLS from the mud index's [openssl](openssl.toml).
- **Off:** GSSAPI, LDAP, translations, and the `psql` program and server.
- **One file:** PostgreSQL's helper libraries and OpenSSL's code are inside the installed `libpq.a` (`libpq.lib` on Windows), so a project that links libpq names no OpenSSL. One that uses OpenSSL itself adds it as well; both then have the same one.

## If you need more

| For | Add | Set | Note |
|---|---|---|---|
| A C++ interface | libpqxx | | Linux and macOS. |
| OpenSSL in your own code | openssl | | |

## Platforms

- **Windows:** built with PostgreSQL's own Meson build. Ninja comes with Visual Studio; Meson and Perl you install.

## Warnings

- **`sslmode=verify-full` needs to be told the certificates.** Give the file of your server's authority with `sslrootcert`. `sslrootcert=system` looks in the folder this OpenSSL was built for, which holds none: set the environment variable `SSL_CERT_FILE` to your system's file, on Debian and Ubuntu `/etc/ssl/certs/ca-certificates.crt`.

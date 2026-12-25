---
description: PostgreSQL's client library for C
licence: PostgreSQL
categories: Databases
documentation: https://www.postgresql.org/docs/current/libpq.html
winget: StrawberryPerl.StrawberryPerl
pip: meson
---

## What you get

- **On:** the client library with password and SCRAM authentication.
- **Off:** TLS, on every system; GSSAPI, LDAP, translations, and the `psql` program and server.
- **One file:** PostgreSQL installs its helper libraries beside libpq; here they are inside `libpq.a`, so one library is all you link.

## If you need more

| For | Add | Set | Note |
|---|---|---|---|
| A C++ interface | libpqxx | | Linux and macOS. |
| Encrypted connections | | | Not available yet: the recipe configures PostgreSQL without OpenSSL. |

## Platforms

- **Windows:** built with PostgreSQL's own Meson build. Ninja comes with Visual Studio; Meson and Perl you install.

## Warnings

- **No TLS.** A server that requires it (`sslmode=require`, as most hosted PostgreSQL does) refuses the connection. Keep the system's PostgreSQL for such a program: `mud` leaves a library on the machine until you add it.

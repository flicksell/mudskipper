---
description: HTTP server and web application framework for C++17 and later
licence: MIT
categories: Web, Networking
documentation: https://github.com/drogonframework/drogon/wiki
apt: uuid-dev
dnf: libuuid-devel
pacman: util-linux-libs
---

## What you get

- **On:** the web framework: routing, controllers, filters, sessions, static files, WebSocket, the HTTP client, JSON through [jsoncpp](jsoncpp.toml), gzip through [zlib](zlib.toml).
- **Off:** the database layer (ORM) with its PostgreSQL, MySQL, SQLite and Redis clients, TLS, and the `drogon_ctl` program.
- **Used when you add it:** Brotli, YAML configuration files, asynchronous DNS.

## If you need more

| For | Add | Set | Note |
|---|---|---|---|
| PostgreSQL | libpq | `BUILD_ORM = true` `BUILD_POSTGRESQL = true` | The mud index builds libpq without TLS, so the connection to the server is not encrypted. |
| SQLite | sqlite3 | `BUILD_ORM = true` `BUILD_SQLITE = true` | |
| Redis | hiredis | `BUILD_ORM = true` `BUILD_REDIS = true` | Drogon offers Redis only with its ORM on. |
| MySQL, MariaDB | | | Not available from the mud index: Drogon asks for a package named `MySQL`, and [mariadb-connector-c](mariadb-connector-c.toml) does not answer to that name. |
| HTTPS, WSS | openssl | `trantor.TRANTOR_USE_TLS = "openssl"` | TLS is in [trantor](trantor.toml), Drogon's network library, which the mud index builds without it. |
| Brotli responses | brotli | | |
| YAML configuration files | yaml-cpp | | JSON configuration files need nothing. |
| Asynchronous DNS | c-ares | | trantor uses it when it is there. |
| The `drogon_ctl` program | | `BUILD_CTL = true` | |

A small server to start from is the [drogon-api](../examples/drogon-api/) example.

Drogon's own repository, a different build from this recipe, has been built with `mud` on all three systems with PostgreSQL, SQLite, Redis, OpenSSL, Brotli, c-ares and yaml-cpp together ([how](../docs/notes/wrapped-projects.md#drogon-and-userver)).

## Platforms

- **Linux:** Drogon takes the UUID library from the machine and does not configure without its headers.

## Warnings

- **Plain HTTP only until you add TLS.** Put a proxy that ends TLS in front of the program, or add OpenSSL as above.

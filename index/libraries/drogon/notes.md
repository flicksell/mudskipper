## What you get

- **On:** the web framework: routing, controllers, filters, sessions, static files, WebSocket, the HTTP client, JSON through [jsoncpp](../jsoncpp), gzip through [zlib](../zlib).
- **Off:** the database layer (ORM) with its PostgreSQL, MySQL, SQLite and Redis clients, TLS, and the `drogon_ctl` program.
- **Used when you add it:** Brotli, YAML configuration files, asynchronous DNS.

## If you need more

| For | Add | Set | Note |
|---|---|---|---|
| PostgreSQL | libpq | `BUILD_ORM = true` `BUILD_POSTGRESQL = true` `BUILD_MYSQL = false` | |
| SQLite | sqlite3 | `BUILD_ORM = true` `BUILD_SQLITE = true` `BUILD_MYSQL = false` | |
| Redis | hiredis | `BUILD_ORM = true` `BUILD_REDIS = true` `BUILD_MYSQL = false` | Drogon offers Redis only with its ORM on. |
| MySQL, MariaDB | | `BUILD_ORM = true` `BUILD_MYSQL = true` `deps = ["mariadb-connector-c"]` | Linux and macOS. Drogon finds MySQL with a CMake module of its own, which does not say what library it means, so [mariadb-connector-c](../mariadb-connector-c) is named in `deps`. |
| HTTPS, WSS | openssl | `trantor.TRANTOR_USE_TLS = "openssl"` | TLS is in [trantor](../trantor), Drogon's network library, which the mud index builds without it. |
| Brotli responses | brotli | | |
| YAML configuration files | yaml-cpp | | JSON configuration files need nothing. |
| Asynchronous DNS | c-ares | | trantor uses it when it is there. |
| The `drogon_ctl` program | | `BUILD_CTL = true` | |

A small server to start from is the [drogon-api](https://github.com/flicksell/mudskipper/tree/main/examples/drogon-api) example.

With `BUILD_ORM`, Drogon looks for MySQL unless `BUILD_MYSQL = false` is set, and a build stops on a Windows machine that has it installed.

All of these but MySQL also build together on Linux, macOS and Windows, in Drogon's own repository with `mud` ([the settings](https://github.com/flicksell/mudskipper/blob/main/docs/notes/wrapped-projects.md#drogon-and-userver)).

## Platforms

- **Linux:** Drogon takes the UUID library from the machine and does not configure without its headers. On openSUSE install `libuuid-devel`, and on Alpine `util-linux-dev`.

## Warnings

- **Plain HTTP only until you add TLS.** Put a proxy that ends TLS in front of the program, or add OpenSSL as above.

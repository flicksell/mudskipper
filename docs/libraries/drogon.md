### Linux needs `uuid-dev`

Drogon requires the system's UUID library there: `sudo apt install uuid-dev` on Debian and Ubuntu, `sudo dnf install libuuid-devel` on Fedora. A small server to start from: the [drogon-api](../../examples/drogon-api/) example.

### Features the entry turns off

The index builds Drogon's web framework alone. Each of these is an option of Drogon that the entry sets to `OFF`:

| To have | Set to `true` | Also add |
|---|---|---|
| The ORM | `BUILD_ORM` | nothing |
| PostgreSQL | `BUILD_ORM`, `BUILD_POSTGRESQL` | `mud add libpq` |
| SQLite | `BUILD_ORM`, `BUILD_SQLITE` | `mud add sqlite3` |
| Redis | `BUILD_ORM`, `BUILD_REDIS` | `mud add hiredis` |
| MySQL | `BUILD_ORM`, `BUILD_MYSQL` | on Linux and macOS, [mariadb-connector-c](mariadb-connector-c.md), as below |
| The `drogon_ctl` program | `BUILD_CTL` | nothing |

In Drogon's own CMake file every database, and Redis too, is available only when `BUILD_ORM` is on. The libraries have to be named in your `mud.toml`, because Drogon looks them up as optional and `mud` gives a library only the optional ones your project names. For PostgreSQL:

```toml
[dependencies]
drogon = { options = { BUILD_ORM = true, BUILD_POSTGRESQL = true, BUILD_MYSQL = false } }
```

and then `mud add libpq`. `BUILD_MYSQL = false` is for machines that have MySQL installed, which Drogon would find. Drogon looks for MySQL with a CMake module of its own, which does not say what library it means, so there the client is named in Drogon's own line, with `deps = ["mariadb-connector-c"]` beside `options`.

These settings have not been measured with the entry. What was: Drogon's own repository, with everything on, builds with `mud` on Linux, macOS and Windows with PostgreSQL, SQLite and Redis, without MySQL ([how](../notes/wrapped-projects.md#drogon-and-userver)).

### Also left out

- **TLS.** Drogon's network library, [trantor](trantor.md), is built with `TRANTOR_USE_TLS = "none"`.
- **Brotli and YAML configuration files.** Drogon looks for both and does without when they are missing, as they were in the measured builds. `mud add brotli` and `mud add yaml-cpp` give them to it.

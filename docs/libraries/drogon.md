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
| MySQL | `BUILD_ORM`, `BUILD_MYSQL` | a MySQL or MariaDB client, which the index does not have |
| The `drogon_ctl` program | `BUILD_CTL` | nothing |

In Drogon's own CMake file every database, and Redis too, is available only when `BUILD_ORM` is on. The libraries have to be named in your `mud.toml`, because Drogon looks them up as optional and `mud` gives a library only the optional ones your project names. For PostgreSQL:

```toml
[dependencies]
drogon = { options = { BUILD_ORM = true, BUILD_POSTGRESQL = true } }
```

and then `mud add libpq`.

These settings have not been measured with the entry. What was: Drogon's own repository, with everything on, builds with `mud` on Linux and macOS with PostgreSQL, SQLite and Redis, and on Windows with SQLite and Redis ([how](../notes/wrapped-projects.md#drogon-and-userver)).

### PostgreSQL on Windows

[libpq](libpq.md) does not build on Windows: its recipe is a Unix one. So Drogon has no PostgreSQL from the index there.

### Also left out

- **TLS.** Drogon's network library, [trantor](trantor.md), is built with `TRANTOR_USE_TLS = "none"`.
- **Brotli and YAML configuration files.** Drogon looks for both and does without when they are missing, as they were in the measured builds. `mud add brotli` and `mud add yaml-cpp` give them to it.

# drogon-api

A JSON endpoint in the web framework `drogon`. For a server in a single header, see [http-server](../http-server/).

`--check` serves on a free port, asks itself once with Drogon's own client and stops:

```mud
$ mud run -- --check
...
GET /greet/mud  200 Hello, mud! (3 letters)
```

Without it, `mud run` serves `http://127.0.0.1:8080/greet/you` until you press Ctrl+C.

On Linux, Drogon needs the system's UUID library: `sudo apt install uuid-dev` on Debian and Ubuntu.

Look at:

- `mud.toml` names one library. `mud tree` shows the ones it brought: `trantor`, `jsoncpp` and `zlib`.
- `mud info drogon`: the index entry turns Drogon's database clients off. To have one, turn it on again in `mud.toml`, as [Dependencies](../../docs/dependencies.md) shows for `options`.

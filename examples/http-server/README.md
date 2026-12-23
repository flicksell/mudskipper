# http-server

A JSON API that keeps notes in memory, with the header-only `cpp-httplib` and `nlohmann-json`. For a larger framework, see [drogon-api](../drogon-api/).

`--check` serves on a free port, sends three requests to itself and stops:

```mud
$ mud run -- --check
...
POST /notes  201 {"id":1}
POST /notes  400 {"error":"send {\"text\": \"...\"}"}
GET  /notes  200 ["buy milk"]
```

Without it, `mud run` serves `http://127.0.0.1:8080/notes` until you press Ctrl+C. From another terminal:

```sh
curl -d '{"text":"buy milk"}' http://127.0.0.1:8080/notes
curl http://127.0.0.1:8080/notes
```

Look at `check()` in `src/main.cpp`: port `0` lets the system choose, so the check never collides with another program.

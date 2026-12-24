# http-client

Asks GitHub's JSON API about a repository, over HTTPS: `cpr` for the request, on top of `curl`, and `nlohmann-json` for the answer.

```mud
$ mud run -- fmtlib/fmt
...
fmtlib/fmt: A modern formatting library
  stars:   26024
  licence: MIT
```

`--self-test` needs no network. The program starts a small server inside itself (`cpp-httplib`), asks that one, and stops it:

```mud
$ mud run -- --self-test
...
TLS from OpenSSL
fish/mudskipper: A fish that walks
  stars:   42
  licence: MIT
HTTP 404: 
```

Look at:

- The first build takes a minute or two: on Linux and macOS it builds OpenSSL from source, on Windows `curl` uses the system's TLS (`TLS from Schannel`). No other project on the machine builds them again.
- `mud tree` shows who brought `openssl`: `curl` did, and `mud.toml` does not name it.
- On Linux and macOS the build warns that `cpp-httplib` was built without OpenSSL. The server in the self-test speaks plain HTTP, so it needs none.

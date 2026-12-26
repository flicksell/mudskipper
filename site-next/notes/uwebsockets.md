---
description: WebSocket and HTTP server for C++, header-only
licence: Apache-2.0
categories: Web, Networking
---

## Use it

- **Include its headers by their own names:** `#include <App.h>`, not `<uWebSockets/App.h>`.

## Warnings

- **No TLS.** [usockets](usockets.toml), which it runs on, is built without OpenSSL, so `uWS::App` works and `uWS::SSLApp` does not.

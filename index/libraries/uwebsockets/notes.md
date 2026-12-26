## Use it

- **Include its headers by their own names:** `#include <App.h>`, not `<uWebSockets/App.h>`.

## Warnings

- **No TLS.** [usockets](../usockets), which it runs on, is built without OpenSSL, so `uWS::App` works and `uWS::SSLApp` does not.

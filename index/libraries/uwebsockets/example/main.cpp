#include <App.h>

int main() {
    bool routed = false;
    uWS::App app;
    app.get("/*", [&](auto *response, auto *) { routed = true; response->end("hello"); });
    return !routed && !app.constructorFailed() ? 0 : 1;
}

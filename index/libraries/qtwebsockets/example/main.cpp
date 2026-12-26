#include <QWebSocketHandshakeOptions>

int main() {
    QWebSocketHandshakeOptions opts;
    return opts.subprotocols().isEmpty() ? 0 : 1;
}

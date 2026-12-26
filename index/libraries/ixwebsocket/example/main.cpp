#include <ixwebsocket/IXNetSystem.h>
#include <ixwebsocket/IXWebSocket.h>

int main() {
    ix::initNetSystem();
    ix::WebSocket socket;
    socket.setUrl("wss://localhost:8443");
    bool ok = socket.getReadyState() == ix::ReadyState::Closed;
    ix::uninitNetSystem();
    return ok ? 0 : 1;
}

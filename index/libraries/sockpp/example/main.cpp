#include <sockpp/tcp_connector.h>

int main() {
    sockpp::initialize();
    sockpp::inet_address address("127.0.0.1", 12345);
    return address.port() == 12345 ? 0 : 1;
}

#include <asio.hpp>

int main() {
    asio::io_context io;
    int ran = 0;
    asio::post(io, [&] { ran = 1; });
    io.run();
    return ran == 1 ? 0 : 1;
}

#include <cstdlib>

#include <spdlog/spdlog.h>

#include <scores/protocol.hpp>

// score-server <port> <clients>
int main(int argc, char** argv) {
  asio::io_context context;
  scores::Server server(context, static_cast<unsigned short>(argc > 1 ? std::atoi(argv[1]) : 7000));
  spdlog::info("waiting at port {}", server.port());
  const int clients = argc > 2 ? std::atoi(argv[2]) : 1;
  server.serve(clients);
  spdlog::info("answered {}", clients);
}

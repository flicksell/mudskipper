#include <cstdlib>
#include <iostream>

#include <scores/protocol.hpp>

// score-server <port> <clients>
int main(int argc, char** argv) {
  asio::io_context context;
  scores::Server server(context, static_cast<unsigned short>(argc > 1 ? std::atoi(argv[1]) : 7000));
  std::cout << "waiting at port " << server.port() << std::endl;
  const int clients = argc > 2 ? std::atoi(argv[2]) : 1;
  server.serve(clients);
  std::cout << "answered " << clients << "\n";
}

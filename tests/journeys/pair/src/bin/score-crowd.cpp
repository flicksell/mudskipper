// Many players at once, to try the server.
#include <iostream>
#include <thread>
#include <vector>

#include <scores/protocol.hpp>

int main() {
  asio::io_context context;
  scores::Server server(context, 0);
  std::thread serving([&server] { server.serve(20); });
  std::vector<std::thread> players;
  for (int i = 0; i < 20; ++i) {
    players.emplace_back([i, port = server.port()] { scores::exchange("127.0.0.1", port, {{"player", i}}); });
  }
  for (std::thread& player : players) player.join();
  serving.join();
  std::cout << "20 players were answered\n";
}

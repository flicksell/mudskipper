#pragma once

#include <string>
#include <vector>

#include <asio.hpp>
#include <msgpack.hpp>

namespace scores {

struct Score {
  std::string player;
  int points = 0;
  MSGPACK_DEFINE(player, points)
};

// A message on the wire: its length in four bytes, the highest first, then MessagePack.
void send(asio::ip::tcp::socket& socket, const std::vector<Score>& scores);
std::vector<Score> receive(asio::ip::tcp::socket& socket);

// Answers clients one after another: each sends its scores and gets the best of all.
class Server {
 public:
  Server(asio::io_context& context, unsigned short port);
  unsigned short port() const { return acceptor_.local_endpoint().port(); }
  void serve(int clients);

 private:
  asio::ip::tcp::acceptor acceptor_;
  std::vector<Score> best_;
};

std::vector<Score> exchange(const std::string& host, unsigned short port, const std::vector<Score>& mine);

}  // namespace scores

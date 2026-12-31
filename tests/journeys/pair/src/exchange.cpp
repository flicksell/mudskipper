#include <scores/protocol.hpp>

#include <algorithm>
#include <exception>

namespace scores {

using asio::ip::tcp;

Server::Server(asio::io_context& context, unsigned short port)
    : acceptor_(context, tcp::endpoint(asio::ip::make_address("127.0.0.1"), port)) {}

void Server::serve(int clients) {
  while (clients > 0) {
    tcp::socket socket = acceptor_.accept();
    std::vector<Score> sent;
    try {
      sent = receive(socket);
    } catch (const std::exception&) {
      continue;  // it went away without a word
    }
    best_.insert(best_.end(), sent.begin(), sent.end());
    std::stable_sort(best_.begin(), best_.end(), [](const Score& a, const Score& b) { return a.points > b.points; });
    if (best_.size() > 3) best_.resize(3);
    send(socket, best_);
    --clients;
  }
}

std::vector<Score> exchange(const std::string& host, unsigned short port, const std::vector<Score>& mine) {
  asio::io_context context;
  tcp::socket socket(context);
  asio::connect(socket, tcp::resolver(context).resolve(host, std::to_string(port)));
  send(socket, mine);
  return receive(socket);
}

}  // namespace scores

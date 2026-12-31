#include <scores/protocol.hpp>

#include <array>
#include <cstdint>
#include <stdexcept>

namespace scores {

void send(asio::ip::tcp::socket& socket, const std::vector<Score>& scores) {
  msgpack::sbuffer body;
  msgpack::pack(body, scores);
  const auto size = static_cast<std::uint32_t>(body.size());
  const std::array<unsigned char, 4> head{static_cast<unsigned char>(size >> 24), static_cast<unsigned char>(size >> 16),
                                          static_cast<unsigned char>(size >> 8), static_cast<unsigned char>(size)};
  asio::write(socket, std::array<asio::const_buffer, 2>{asio::buffer(head), asio::buffer(body.data(), body.size())});
}

std::vector<Score> receive(asio::ip::tcp::socket& socket) {
  std::array<unsigned char, 4> head{};
  asio::read(socket, asio::buffer(head));
  const std::uint32_t size = std::uint32_t{head[0]} << 24 | std::uint32_t{head[1]} << 16 |
                             std::uint32_t{head[2]} << 8 | std::uint32_t{head[3]};
  if (size > 1 << 20) throw std::runtime_error("too long a message");
  std::string body(size, '\0');
  asio::read(socket, asio::buffer(body));
  return msgpack::unpack(body.data(), body.size()).get().as<std::vector<Score>>();
}

}  // namespace scores

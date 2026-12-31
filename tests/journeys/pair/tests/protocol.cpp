#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <thread>

#include <scores/protocol.hpp>

TEST_CASE("the best of all come back") {
  asio::io_context context;
  scores::Server server(context, 0);
  std::thread serving([&server] { server.serve(2); });
  const auto first = scores::exchange("127.0.0.1", server.port(), {{"Ada", 10}, {"Bob", 30}});
  const auto second = scores::exchange("127.0.0.1", server.port(), {{"Eve", 20}, {"Joe", 5}});
  serving.join();
  REQUIRE(first.size() == 2);
  CHECK(first[0].player == "Bob");
  REQUIRE(second.size() == 3);
  CHECK(second[1].player == "Eve");
  CHECK(second[2].points == 10);
}

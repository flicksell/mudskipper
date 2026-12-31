#include <cstdlib>
#include <exception>
#include <iostream>

#include <scores/protocol.hpp>

// score-client <port> <player> <points>
int main(int argc, char** argv) {
  if (argc < 4) {
    std::cerr << "usage: score-client <port> <player> <points>\n";
    return 2;
  }
  try {
    const auto best = scores::exchange("127.0.0.1", static_cast<unsigned short>(std::atoi(argv[1])),
                                       {{argv[2], std::atoi(argv[3])}});
    for (const scores::Score& score : best) std::cout << score.player << " " << score.points << "\n";
  } catch (const std::exception& error) {
    std::cerr << "score-client: " << error.what() << "\n";
    return 1;
  }
}

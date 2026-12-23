#include <iostream>

#include "base64/base64.hpp"

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: decode <base64>\n";
    return 64;
  }
  const auto bytes = base64::decode(argv[1]);
  if (!bytes) {
    std::cerr << "not Base64: " << argv[1] << '\n';
    return 1;
  }
  std::cout << *bytes << '\n';
}

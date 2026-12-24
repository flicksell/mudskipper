#include <iostream>

#include "base64/base64.hpp"

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: encode <text>\n";
    return 64;
  }
  std::cout << base64::encode(argv[1]) << '\n';
}

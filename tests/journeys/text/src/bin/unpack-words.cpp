#include <fstream>
#include <iostream>
#include <iterator>

#include <words/words.hpp>

int main(int argc, char** argv) {
  std::ifstream in(argc > 1 ? argv[1] : "counts.zst", std::ios::binary);
  std::cout << words::unpack({std::istreambuf_iterator<char>(in), {}});
}

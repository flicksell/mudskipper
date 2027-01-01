#include <tally/count.hpp>

#include <cstdlib>
#include <fstream>
#include <iostream>

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "give me a file and its words\n";
    return 2;
  }
  std::ifstream in(argv[1]);
  const int words = count(in).words;
  std::cout << argv[1] << " has " << words << " words\n";
  return in.eof() && words == std::atoi(argv[2]) ? 0 : 1;
}

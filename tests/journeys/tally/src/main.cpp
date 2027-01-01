#include <tally/count.hpp>

#include <cstring>
#include <fstream>
#include <iostream>

int main(int argc, char** argv) {
  if (argc == 2 && !std::strcmp(argv[1], "--version")) {
    std::cout << version() << '\n';
    return 0;
  }
  if (argc != 2) {
    std::cerr << "usage: tally <file>\n";
    return 2;
  }
  std::ifstream in(argv[1]);
  if (!in) {
    std::cerr << "no such file: " << argv[1] << '\n';
    return 1;
  }
  const Count found = count(in);
  std::cout << found.lines << " lines, " << found.words << " words\n";
}

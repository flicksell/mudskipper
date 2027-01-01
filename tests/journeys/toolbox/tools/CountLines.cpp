#include <iostream>
#include <lines.hpp>

int main(int argc, char** argv) {
  std::cout << read_lines(argc > 1 ? argv[1] : beside(argv[0], "words.txt")).size() << " lines\n";
}

#include <algorithm>
#include <iostream>
#include <lines.hpp>

int main(int argc, char** argv) {
  auto lines = read_lines(argc > 1 ? argv[1] : beside(argv[0], "words.txt"));
  std::sort(lines.begin(), lines.end());
  for (const auto& line : lines) std::cout << line << '\n';
}

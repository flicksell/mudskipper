// The titles in a feed that was saved to a file, one a line.
#include <fstream>
#include <iostream>
#include <iterator>

#include <feeds/feed.hpp>

int main(int argc, char** argv) {
  std::ifstream in(argc > 1 ? argv[1] : "tests/news.xml");
  const std::string xml{std::istreambuf_iterator<char>(in), {}};
  for (const feeds::Entry& entry : feeds::parse(xml).entries) std::cout << entry.title << "\n";
}

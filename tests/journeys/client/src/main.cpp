#include <exception>
#include <iostream>
#include <string>

#include <feeds/feed.hpp>

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: feeds <url> [<file with certificates>]\n";
    return 2;
  }
  try {
    const feeds::Feed feed = feeds::parse(feeds::fetch(argv[1], argc > 2 ? argv[2] : ""));
    std::cout << feed.title << ": " << feed.entries.size() << " entries\n";
    for (const feeds::Entry& entry : feed.entries) std::cout << "  " << entry.date << "  " << entry.title << "\n";
  } catch (const std::exception& error) {
    std::cerr << "feeds: " << error.what() << "\n";
    return 1;
  }
}

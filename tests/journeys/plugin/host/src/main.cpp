#include <exception>
#include <iostream>

#include "plugin.hpp"

// host <folder of the plugins> <text>
int main(int argc, char** argv) {
  if (argc < 3) {
    std::cerr << "usage: host <folder of the plugins> <text>\n";
    return 2;
  }
  try {
    for (const Plugin& plugin : load_all(argv[1])) std::cout << plugin.name() << ": " << plugin.apply(argv[2]) << "\n";
  } catch (const std::exception& error) {
    std::cerr << "host: " << error.what() << "\n";
    return 1;
  }
}

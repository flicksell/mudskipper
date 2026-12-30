#include <iostream>

#include "../plugin.hpp"

int main(int argc, char** argv) {
  for (const Plugin& plugin : load_all(argc > 1 ? argv[1] : ".")) std::cout << plugin.name() << "\n";
}

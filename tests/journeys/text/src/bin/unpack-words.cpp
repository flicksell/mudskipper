#include <fstream>
#include <iostream>
#include <iterator>

#include <words/words.hpp>

#ifdef _WIN32
#include <windows.h>
#endif

int main(int argc, char** argv) {
#ifdef _WIN32
  SetConsoleOutputCP(CP_UTF8);
#endif
  std::ifstream in(argc > 1 ? argv[1] : "counts.zst", std::ios::binary);
  std::cout << words::unpack({std::istreambuf_iterator<char>(in), {}});
}

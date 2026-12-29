// second <file>: the same, with a number from a header that `embed` wrote for this program's build.
#include <fstream>
#include "number.hpp"
#ifndef TC_FLAVOUR
#define TC_FLAVOUR 0
#endif
int main(int, char** arguments) {
  std::ofstream(arguments[1]) << "extern const int second;\nconst int second = "
                              << number * 100 + 20 + TC_FLAVOUR << ";\n";
}

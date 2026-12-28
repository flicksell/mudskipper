// As that of `motto`, with a library: the build needs fmt for the target and for this machine.
#include <fmt/format.h>

#include <fstream>
#include <string>

#ifndef TC_FLAVOUR
#define TC_FLAVOUR 0
#endif

int main(int, char** arguments) {
  std::string line;
  std::getline(std::ifstream(arguments[1]), line);
  std::ofstream(arguments[2]) << fmt::format(
      "extern const char* const motto = \"{}\";\nextern const int written_by = {};\n", line, TC_FLAVOUR);
}

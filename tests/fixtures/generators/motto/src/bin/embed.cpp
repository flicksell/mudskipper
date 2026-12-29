// embed <text file> <C++ file>: writes the first line of the text as a C++ string, and which build
// of this program did.
#include <fstream>
#include <string>

#ifndef TC_FLAVOUR
#define TC_FLAVOUR 0
#endif

int main(int, char** arguments) {
  std::string line;
  std::getline(std::ifstream(arguments[1]), line);
  std::ofstream(arguments[2]) << "extern const char* const motto = \"" << line << "\";\n"
                              << "extern const int written_by = " << TC_FLAVOUR << ";\n";
}

// Writes a function that says what this program was compiled with: writer <file> <function>
#include <fstream>
#ifndef TC_FLAVOUR
#define TC_FLAVOUR 0
#endif
int main(int, char** arguments) {
  std::ofstream(arguments[1]) << "int " << arguments[2] << "() { return " << 42 + TC_FLAVOUR << "; }\n";
}

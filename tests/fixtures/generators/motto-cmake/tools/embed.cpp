// embed <file> <name>: writes a constant that says which build of this program wrote it.
#include <fstream>
#ifndef TC_FLAVOUR
#define TC_FLAVOUR 0
#endif
int main(int, char** arguments) {
  std::ofstream(arguments[1]) << "extern const int " << arguments[2] << ";\nconst int " << arguments[2]
                              << " = " << 10 + TC_FLAVOUR << ";\n";
}

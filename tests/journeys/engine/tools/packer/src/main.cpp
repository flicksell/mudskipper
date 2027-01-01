// Turns a text into a C++ file: packer <text> <file to write>
#include <fstream>
#include <iostream>
#include <string>

int main(int count, char** arguments) {
  if (count != 3) {
    std::cerr << "packer <text> <file>\n";
    return 2;
  }
  std::ifstream in(arguments[1]);
  std::ofstream out(arguments[2]);
  out << "extern const char* const level;\nconst char* const level = \"";
  for (std::string word; in >> word;) out << word << ' ';
  out << "\";\n";
  return in.eof() && out ? 0 : 1;
}

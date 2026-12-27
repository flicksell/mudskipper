#include <fstream>
int main(int, char** arguments) { std::ofstream(arguments[1]) << "int tc_answer() { return 42; }\n"; }

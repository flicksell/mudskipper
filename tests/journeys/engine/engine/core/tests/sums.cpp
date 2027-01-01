// Adds the numbers of a file: sums <file> <what comes out>
#include <cstdlib>
#include <fstream>

int main(int count, char** arguments) {
  if (count != 3) return 2;
  std::ifstream in(arguments[1]);
  int sum = 0;
  for (int number = 0; in >> number;) sum += number;
  return sum == std::atoi(arguments[2]) ? 0 : 1;
}

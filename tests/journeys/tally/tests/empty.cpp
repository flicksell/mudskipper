#include <tally/count.hpp>

#include <sstream>

int main() {
  std::istringstream in("");
  return count(in).words;
}

#pragma once

#include <istream>
#include <string>

struct Count {
  int lines = 0;
  int words = 0;
};

Count count(std::istream& in);
std::string version();

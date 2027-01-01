#include <tally/count.hpp>

#include <letters.h>

#include "version.h"

Count count(std::istream& in) {
  Count found;
  for (std::string line; std::getline(in, line); ++found.lines) {
    bool inside = false;
    for (char c : line) {
      const bool gap = is_gap(c) != 0;
      found.words += !gap && !inside;
      inside = !gap;
    }
  }
  return found;
}

std::string version() { return std::string("tally ") + TALLY_VERSION + " (" + TALLY_COMMIT + ")"; }

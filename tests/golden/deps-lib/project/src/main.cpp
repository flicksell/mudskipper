#include <cstdio>

#include "standin_fmt__fmt.h"
#include "viewer/image.hpp"

int main() {
  std::printf("viewer: decoders = %d, fmt = %d\n", viewer::decoders(), standin_fmt__fmt());
  return viewer::decoders() == 2 && standin_fmt__fmt() == 1 ? 0 : 1;
}

#include "standin_Catch2__Catch2.h"
#include "standin_fmt__fmt.h"
#include "viewer/image.hpp"

int main() {
  if (viewer::decoders() != 2) return 1;
  if (standin_fmt__fmt() != 1) return 2;
  if (standin_Catch2__Catch2() != 1) return 3;
  return 0;
}

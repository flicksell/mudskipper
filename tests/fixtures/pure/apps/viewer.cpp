#include <cstdio>
#include <cstring>

#include "basic_leaf.hpp"
#include "image.h"
#include "stb_word.h"
#include "version.h"

#ifdef USE_SSL
#define SSL_WORD "ssl"
#else
#define SSL_WORD "no ssl"
#endif

int main(int argc, char** argv) {
  if (argc > 2 && std::strcmp(argv[1], "--check") == 0) {
    std::FILE* here = std::fopen("viewer.cpp", "r"); // the folder that the test starts in
    return here != nullptr && image() > 0 ? 0 : 1;
  }
  std::printf("%s %s %s %s %d\n", TITLE, VIEWER_VERSION, SSL_WORD, STB_WORD, image() + basic_leaf_value());
}

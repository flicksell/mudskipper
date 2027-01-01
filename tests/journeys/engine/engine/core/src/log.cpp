#include "core/log.hpp"

#include <cstdio>

#include "names.h"
#include "version.h"

namespace {
int count = 0;
}

namespace core {

int log(const std::string& text) {
  std::printf("[%s] %s\n", OWN_NAME, text.c_str());
  return ++count;
}

std::string version() { return std::string("engine ") + ENGINE_VERSION + " at " + ENGINE_COMMIT; }

}  // namespace core

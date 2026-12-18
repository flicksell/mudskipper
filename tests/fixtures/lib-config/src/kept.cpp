#include "libcfg/api.hpp"

namespace libcfg {

namespace {
int& excluded_flag() {
  static int flag = 0;
  return flag;
}
} // namespace

int value() { return 10; }
void mark_excluded() { excluded_flag() = 1; }
int was_excluded() { return excluded_flag(); }

} // namespace libcfg

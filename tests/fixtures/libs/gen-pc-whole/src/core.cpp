#include "gen_pc_whole.hpp"

int& gen_pc_parts() {
  static int parts = 0;
  return parts;
}

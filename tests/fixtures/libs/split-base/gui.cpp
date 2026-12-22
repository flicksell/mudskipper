#include "split_base.hpp"
#include <cmath>
int split_gui_value() { return split_core_value() + static_cast<int>(std::floor(2.5)); }

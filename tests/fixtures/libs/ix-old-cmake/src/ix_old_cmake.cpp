#include "ix_old_cmake.hpp"
#include "basic_leaf.hpp"
#include "ix_base.hpp"

int ix_old_cmake_value() {
    return ix_base_value() + basic_leaf_value() + 600;
}

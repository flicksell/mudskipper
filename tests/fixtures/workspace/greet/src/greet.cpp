#include "greet/greet.hpp"
#include "basic_leaf.hpp"

int greet::value() { return basic_leaf_value() + 1000; }

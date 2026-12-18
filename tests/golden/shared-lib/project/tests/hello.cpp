#include "greet/greet.hpp"

int main() { return greet::message("you") == "Hello, you!" && GREET_SHARED == 1 ? 0 : 1; }

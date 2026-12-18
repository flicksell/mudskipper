#include "calc/calc.hpp"
#include "check.hpp"

int main() { return check(calc::add(2, 3) == 5); }

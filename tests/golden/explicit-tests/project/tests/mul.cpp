#include "calc/calc.hpp"
#include "check.hpp"

int expected_product();

int main() { return check(calc::mul(6, 7) == expected_product()); }

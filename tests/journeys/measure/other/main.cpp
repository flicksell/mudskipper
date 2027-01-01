#include <measure/length.hpp>

#include <cstdio>

int main() { std::printf("%s with measure %s\n", measure::text(measure::feet(100)).c_str(), MEASURE_VERSION); }

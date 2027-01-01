#include <almanac/sky.hpp>

int main() { return sky::year(150) == 1 && sky::clock_runs() && sky_checksum("a") == 7 * 31 + 97 ? 0 : 1; }

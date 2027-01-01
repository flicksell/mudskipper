#pragma once

#ifndef SKY_STATIC
#error "link the library sky"
#endif

extern "C" unsigned sky_checksum(const char* text);

namespace sky {
double year(double million_kilometres);  // in years of the Earth
bool clock_runs();
}  // namespace sky

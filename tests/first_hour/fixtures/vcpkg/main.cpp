#include <iostream>
#include <zlib.h>

int main() { std::cout << "packed with zlib " << zlibVersion() << "\n"; }

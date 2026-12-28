#include <cstdio>
#ifndef TC_FLAVOUR
#define TC_FLAVOUR 0
#endif
extern const int first;
extern const int second;
int main() { std::printf("%d %d %d\n", TC_FLAVOUR, first, second); }

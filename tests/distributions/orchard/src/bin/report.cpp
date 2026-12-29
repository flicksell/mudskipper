#include <orchard/store.hpp>
#include <cstdio>
int main(int c, char** v) { for (int i = 1; i < c; i++) std::printf("[%s]", v[i]); std::printf(" report\n"); return 7; }

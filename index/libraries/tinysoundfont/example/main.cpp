#define TSF_IMPLEMENTATION
#include <tsf.h>

int main() {
    const char junk[64] = {};
    return tsf_load_memory(junk, sizeof junk) == nullptr ? 0 : 1;
}

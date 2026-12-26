#include <tinyexr.h>

int main() {
    const unsigned char junk[16] = {};
    return IsEXRFromMemory(junk, sizeof junk) == TINYEXR_SUCCESS ? 1 : 0;
}

#include <opusfile.h>

int main() {
    const unsigned char junk[64] = {};
    int error = 0;
    OggOpusFile* file = op_test_memory(junk, sizeof junk, &error);
    return file == nullptr && error != 0 ? 0 : 1;
}

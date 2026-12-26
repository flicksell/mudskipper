#define DR_WAV_IMPLEMENTATION
#include <dr_wav.h>

int main() {
    return drwav_version_string() != nullptr ? 0 : 1;
}

#define MINIMP3_IMPLEMENTATION
#include <minimp3.h>

int main() {
    mp3dec_t decoder;
    mp3dec_init(&decoder);
    const unsigned char junk[64] = {};
    mp3d_sample_t samples[MINIMP3_MAX_SAMPLES_PER_FRAME];
    mp3dec_frame_info_t info;
    return mp3dec_decode_frame(&decoder, junk, sizeof junk, samples, &info);
}

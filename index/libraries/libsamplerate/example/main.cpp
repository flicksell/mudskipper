#include <samplerate.h>

int main() {
    float in[64] = {};
    float out[256] = {};
    SRC_DATA data = {};
    data.data_in = in;
    data.data_out = out;
    data.input_frames = 64;
    data.output_frames = 256;
    data.src_ratio = 2.0;
    return src_simple(&data, SRC_LINEAR, 1);
}

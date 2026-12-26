#include <transcoder/basisu_transcoder.h>

int main() {
    basist::basisu_transcoder_init();
    return basist::basis_get_bytes_per_block_or_pixel(basist::transcoder_texture_format::cTFRGBA32) == 4 ? 0 : 1;
}

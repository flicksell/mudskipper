#include <sixel.h>

int main() {
    sixel_dither_t *dither = nullptr;
    SIXELSTATUS st = sixel_dither_new(&dither, 16, nullptr);
    if (SIXEL_FAILED(st) || !dither) return 1;
    sixel_dither_unref(dither);
    return 0;
}

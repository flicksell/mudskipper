#define PL_MPEG_IMPLEMENTATION
#include <stdio.h>
#include <pl_mpeg.h>

int main() {
    unsigned char junk[64] = {};
    plm_buffer_t* buffer = plm_buffer_create_with_memory(junk, sizeof junk, 0);
    bool ok = plm_buffer_get_size(buffer) == sizeof junk;
    plm_buffer_destroy(buffer);
    return ok ? 0 : 1;
}

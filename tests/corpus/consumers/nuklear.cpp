#define NK_IMPLEMENTATION
#include <nuklear.h>

int main() {
    static unsigned char mem[4096];
    nk_context ctx{};
    if (!nk_init_fixed(&ctx, mem, sizeof(mem), nullptr)) return 1;
    nk_free(&ctx);
    return 0;
}

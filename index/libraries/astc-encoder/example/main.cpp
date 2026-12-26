#include <astcenc.h>

int main() {
    astcenc_config config;
    if (astcenc_config_init(ASTCENC_PRF_LDR, 6, 6, 1, ASTCENC_PRE_MEDIUM, 0, &config) != ASTCENC_SUCCESS) return 1;
    astcenc_context* context = nullptr;
    if (astcenc_context_alloc(&config, 1, &context, nullptr) != ASTCENC_SUCCESS) return 2;
    astcenc_context_free(context);
    return 0;
}

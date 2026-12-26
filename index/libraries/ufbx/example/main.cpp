#include <ufbx.h>

int main() {
    const char junk[64] = {};
    ufbx_error error;
    ufbx_scene* scene = ufbx_load_memory(junk, sizeof junk, nullptr, &error);
    return scene == nullptr && error.type != UFBX_ERROR_NONE ? 0 : 1;
}

#define SOKOL_IMPL
#define SOKOL_DUMMY_BACKEND
#include <sokol_gfx.h>
#include <sokol_time.h>

int main() {
    sg_desc desc = {};
    sg_setup(&desc);
    bool ok = sg_isvalid();
    sg_shutdown();
    return ok ? 0 : 1;
}

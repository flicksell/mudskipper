#include <ogg/ogg.h>

int main() {
    ogg_sync_state state;
    if (ogg_sync_init(&state) != 0) return 1;
    ogg_sync_clear(&state);
    return 0;
}

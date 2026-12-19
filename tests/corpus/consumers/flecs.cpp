#include <flecs.h>

int main() {
    ecs_world_t* world = ecs_init();
    if (!world) return 1;
    ecs_entity_t e = ecs_new(world);
    bool alive = ecs_is_alive(world, e);
    ecs_fini(world);
    return alive ? 0 : 1;
}

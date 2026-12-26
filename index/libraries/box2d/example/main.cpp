#include <box2d/box2d.h>

int main() {
    b2WorldDef def = b2DefaultWorldDef();
    b2WorldId world = b2CreateWorld(&def);
    bool ok = b2World_IsValid(world);
    b2DestroyWorld(world);
    return ok ? 0 : 1;
}

#include <chrono>
#include <reactphysics3d/reactphysics3d.h>

int main() {
    reactphysics3d::PhysicsCommon physics;
    reactphysics3d::PhysicsWorld* world = physics.createPhysicsWorld();
    world->update(0.1f);
    bool ok = world->getNbRigidBodies() == 0;
    physics.destroyPhysicsWorld(world);
    return ok ? 0 : 1;
}

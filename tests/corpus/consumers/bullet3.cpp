// Bullet installs its headers under include/bullet; its package may or may not add that folder.
#if __has_include(<btBulletCollisionCommon.h>)
#include <btBulletCollisionCommon.h>
#else
#include <bullet/btBulletCollisionCommon.h>
#endif

int main() {
    btDefaultCollisionConfiguration configuration;
    btCollisionDispatcher dispatcher(&configuration);
    return dispatcher.getNumManifolds() == 0 ? 0 : 1;
}

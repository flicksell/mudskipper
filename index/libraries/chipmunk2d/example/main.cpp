#include <chipmunk/chipmunk.h>

int main() {
    cpSpace* space = cpSpaceNew();
    cpSpaceSetGravity(space, cpv(0, -10));
    cpBody* ball = cpSpaceAddBody(space, cpBodyNew(1, 1));
    cpSpaceStep(space, 0.1);
    bool fell = cpBodyGetVelocity(ball).y < 0;
    cpSpaceRemoveBody(space, ball);
    cpBodyFree(ball);
    cpSpaceFree(space);
    return fell ? 0 : 1;
}

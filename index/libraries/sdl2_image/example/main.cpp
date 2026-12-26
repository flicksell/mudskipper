#include <SDL_image.h>

int main(int, char**) {
    const SDL_version *v = IMG_Linked_Version();
    return v != nullptr && v->major == 2 ? 0 : 1;
}

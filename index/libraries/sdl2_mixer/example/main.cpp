#include <SDL_mixer.h>

int main(int, char**) {
    const SDL_version *v = Mix_Linked_Version();
    return v != nullptr && v->major == 2 ? 0 : 1;
}

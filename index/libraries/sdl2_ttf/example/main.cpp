#include <SDL_ttf.h>

int main(int, char**) {
    const SDL_version *v = TTF_Linked_Version();
    return v != nullptr && v->major == 2 ? 0 : 1;
}

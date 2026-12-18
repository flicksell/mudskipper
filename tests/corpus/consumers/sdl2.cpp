#include <SDL2/SDL.h>

int main(int, char**) {
    SDL_version v{};
    SDL_GetVersion(&v);
    return v.major == 2 ? 0 : 1;
}

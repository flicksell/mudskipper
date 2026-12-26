#include <SDL2/SDL.h>

int main(int, char**) {
    SDL_SetMainReady();
    SDL_version v{};
    SDL_GetVersion(&v);
    if (v.major != 2 || SDL_Init(0) != 0) return 1;
    SDL_Quit();
    return 0;
}

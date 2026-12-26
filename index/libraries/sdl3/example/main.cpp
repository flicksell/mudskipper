#include <SDL3/SDL.h>

int main() {
    return SDL_GetVersion() > 0 ? 0 : 1;
}

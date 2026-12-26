#include <SDL3_ttf/SDL_ttf.h>

int main() {
    return TTF_Version() > 0 ? 0 : 1;
}

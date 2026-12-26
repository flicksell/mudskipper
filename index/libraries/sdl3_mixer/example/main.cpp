#include <SDL3_mixer/SDL_mixer.h>

int main() {
    return MIX_Version() > 0 ? 0 : 1;
}

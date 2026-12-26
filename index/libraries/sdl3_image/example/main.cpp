#include <SDL3_image/SDL_image.h>

int main() {
    return IMG_Version() > 0 ? 0 : 1;
}

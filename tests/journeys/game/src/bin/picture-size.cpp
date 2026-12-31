// The size of a picture, read without a window.
#include <cstdio>

#include <SDL3_image/SDL_image.h>

int main(int argc, char** argv) {
  SDL_Surface* picture = IMG_Load(argc > 1 ? argv[1] : "assets/fish.png");
  if (picture == nullptr) {
    std::fprintf(stderr, "%s\n", SDL_GetError());
    return 1;
  }
  std::printf("%d x %d\n", picture->w, picture->h);
  SDL_DestroySurface(picture);
}

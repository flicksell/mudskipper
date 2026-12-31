#include <cstdio>
#include <cstdlib>

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <catcher/game.hpp>

static int fail(const char* what) {
  std::fprintf(stderr, "%s: %s\n", what, SDL_GetError());
  return 1;
}

// `catcher 120` ends after 120 frames.
int main(int argc, char** argv) {
  int frames = argc > 1 ? std::atoi(argv[1]) : -1;
  if (!SDL_Init(SDL_INIT_VIDEO)) return fail("SDL_Init");
  SDL_Window* window = nullptr;
  SDL_Renderer* renderer = nullptr;
  if (!SDL_CreateWindowAndRenderer("catcher", int(catcher::kWidth), int(catcher::kHeight), 0, &window, &renderer)) {
    return fail("SDL_CreateWindowAndRenderer");
  }
  SDL_Texture* picture = catcher::load_picture(renderer, "assets/fish.png");
  if (picture == nullptr) return fail("assets/fish.png");

  catcher::Game game;
  Uint64 last = SDL_GetTicksNS();
  while (game.running && frames != 0) {
    for (SDL_Event event; SDL_PollEvent(&event);) game.handle(event);
    const Uint64 now = SDL_GetTicksNS();
    game.step(float(now - last) / 1e9F);
    last = now;
    catcher::draw(renderer, picture, game);
    SDL_Delay(5);
    if (frames > 0) --frames;
  }
  std::printf("%s: a picture of %dx%d, %d caught, %d missed\n", SDL_GetCurrentVideoDriver(), picture->w, picture->h,
              game.caught, game.missed);
  SDL_DestroyTexture(picture);
  SDL_DestroyRenderer(renderer);
  SDL_DestroyWindow(window);
  SDL_Quit();
  return 0;  // SDL_main.h gives this main() another name on Windows
}
